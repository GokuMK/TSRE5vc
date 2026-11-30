#!/usr/bin/env python3
"""Renders MaSzyna's Python screens outside the game, from a scenario (task maszyna 08).

    screens.py --content <MaSzyna root> --mmd <vehicle .mmd> --scenario <scenario.json> --out <folder>

The screens are run as MaSzyna runs them (scripting/PyInt.cpp): MaSzyna's own base class
(staticFiles/python/local/abstractscreenrenderer.py) and each script in one namespace, the class named after the
file built with the script's folder, switched to RGBA, then render(state) on every refresh and getCommands()
after it. The state is MaSzyna's dictionary (state.py) with the scenario's values, a new one each refresh.

Written to <folder>:
- <label>/<screen>.png at each "shot" of the scenario, frames/<screen>/<seconds>.png for its "frames":
  the screen's whole texture, top row first;
- screens.json: the screens (target part, script, refresh, parameters, size, errors);
- keys.json: per screen, the state's keys it read, wrote and asked for without them being there, in all and
  per shot label (what it read since the previous shot);
- commands.log (what the scripts sent), errors.log (their tracebacks), writes/ (files they wrote, kept out of
  the content; writes/user-data: the scripts' user-data folder, where the logbook keeps its journal);
- with --draw-log, <label>/<screen>.draw.json at each shot: what the screen's last refresh drew, in order (text,
  lines, shapes with their points, fill and width; pictures pasted with their file names and places), to read a
  device's layout from its script's drawing (diff two shots to see what a value changes).

Deterministic: random numbers seeded, Python's hash seeded, the date and the clock the scenario's.
Python 2 scripts are read with py3fix.py's fixes, and shapes drawn as Pillow 4 drew them (pillow4_shapes). Run it with a Python 3 that has Pillow (MaSzyna's build
environment, cmake-build-review/pyenv): see README.md.
"""
import argparse
import builtins
import datetime as _datetime
import importlib.machinery
import json
import os
import random
import re
import sys
import time as _time
import traceback
import types

HERE = os.path.dirname(os.path.abspath(__file__))


def reexec_with_hash_seed():
    # Python's hash() of a string changes from run to run unless PYTHONHASHSEED is set before the interpreter
    # starts; the timetable screen shows one (its "(9xxxxx)" number)
    if os.environ.get('PYTHONHASHSEED') == '0':
        return
    env = {k: v for k, v in os.environ.items() if not k.startswith('PYTHON')}
    env['PYTHONHASHSEED'] = '0'
    os.execve(sys.executable, [sys.executable, '-s', '-P', os.path.abspath(__file__)] + sys.argv[1:], env)


reexec_with_hash_seed()
sys.dont_write_bytecode = True  # no __pycache__ in the content, nor here
sys.path.insert(0, HERE)
import py3fix  # noqa: E402
import state as statemod  # noqa: E402

sys.path.remove(HERE)


# --- the .mmd's screens -------------------------------------------------------------------------------------

def parse_parameters(text):
    """MaSzyna's dictionary_source: key=value pairs split at '&', the keys in lower case, the values strings."""
    out = {}
    for pair in text.split('&'):
        if not pair or pair.startswith('$'):
            continue
        key, _, value = pair.partition('=')
        out[key.lower()] = value
    return out


def mmd_token_text(raw):
    """A token as MaSzyna's parser gives it: quotes taken away, lower case outside them."""
    out, quoted = [], False
    for c in raw:
        if c == '"':
            quoted = not quoted
            continue
        out.append(c if quoted else c.lower())
    return ''.join(out)


def read_screens(mmd_text):
    """The pyscreen: entries of an .mmd, in order: {cab, target, script, updatetime, parameters}."""
    text = re.sub(r'//[^\n]*', '', mmd_text)
    screens, default_update = [], None
    cab = 0
    pos = 0
    pattern = re.compile(r'cab(\d)definition:|pyscreenupdatetime:\s*(\d+)|pyscreen:\s*')
    while True:
        m = pattern.search(text, pos)
        if not m:
            break
        pos = m.end()
        if m.group(1):
            cab = int(m.group(1))
            continue
        if m.group(2):
            default_update = int(m.group(2))
            continue
        entry = {'cab': cab, 'target': None, 'script': None, 'updatetime': None, 'parameters': {}}
        if text[pos:pos + 1] == '{':
            end = text.index('}', pos)
            tokens = text[pos + 1:end].split()
            pos = end + 1
            entry['script'] = mmd_token_text(tokens[0])
            i = 1
            while i < len(tokens):
                key = tokens[i].lower()
                value = tokens[i + 1] if i + 1 < len(tokens) else ''
                if key == 'target:':
                    entry['target'] = mmd_token_text(value)
                elif key == 'updatetime:':
                    entry['updatetime'] = int(value)
                elif key == 'parameters:':
                    entry['parameters'] = parse_parameters(mmd_token_text(value))
                i += 2
        else:
            tokens = text[pos:].split(None, 2)
            entry['target'], entry['script'] = mmd_token_text(tokens[0]), mmd_token_text(tokens[1])
            pos = text.index(tokens[1], pos) + len(tokens[1])
        screens.append(entry)
    for entry in screens:
        if entry['updatetime'] is None:
            entry['updatetime'] = default_update if default_update is not None else 200  # python.updatetime
    return screens


# --- the run's surroundings ---------------------------------------------------------------------------------

class Clock:
    """The scenario's date and time, read by the scripts through datetime and time."""

    def __init__(self, start):
        self.start = start
        self.now = start

    def set(self, seconds):
        self.now = self.start + _datetime.timedelta(seconds=seconds)


def install_clock(clock):
    real = _datetime

    class FakeDateTime(real.datetime):
        @classmethod
        def now(cls, tz=None):
            return clock.now

        @classmethod
        def today(cls):
            return clock.now

        @classmethod
        def utcnow(cls):
            return clock.now

    class FakeDate(real.date):
        @classmethod
        def today(cls):
            return clock.now.date()

    fake = types.ModuleType('datetime')
    fake.__dict__.update({k: v for k, v in real.__dict__.items() if not k.startswith('__')})
    fake.datetime, fake.date = FakeDateTime, FakeDate
    sys.modules['datetime'] = fake

    epoch = lambda: clock.now.timestamp()  # noqa: E731
    _time.time = epoch
    real_localtime, real_gmtime, real_strftime = _time.localtime, _time.gmtime, _time.strftime
    _time.localtime = lambda t=None: real_localtime(epoch() if t is None else t)
    _time.gmtime = lambda t=None: real_gmtime(epoch() if t is None else t)
    _time.strftime = lambda fmt, t=None: real_strftime(fmt, _time.localtime() if t is None else t)


def install_writes_guard(content, out, log):
    """Files the scripts write inside the content go to <out>/writes instead (and are read back from there)."""
    real_open = builtins.open
    writes = os.path.join(out, 'writes')

    def redirected(file):
        if not isinstance(file, (str, os.PathLike)):
            return None
        path = os.path.abspath(os.fspath(file))
        if path != content and not path.startswith(content + os.sep):
            return None
        return os.path.join(writes, os.path.relpath(path, content))

    def guarded_open(file, mode='r', *args, **kwargs):
        target = redirected(file)
        if target is not None:
            if any(c in mode for c in 'wax+'):
                os.makedirs(os.path.dirname(target), exist_ok=True)
                log('write %s -> %s' % (os.fspath(file), target))
                return real_open(target, mode, *args, **kwargs)
            if os.path.exists(target):
                return real_open(target, mode, *args, **kwargs)
        return real_open(file, mode, *args, **kwargs)

    builtins.open = guarded_open
    return real_open


def install_import_fixes(content):
    """Modules imported from the content (`from scripts import led_util`) are read with py3fix's fixes."""

    class FixingLoader(importlib.machinery.SourceFileLoader):
        def get_data(self, path):
            data = super().get_data(path)
            return py3fix.fix(data) if path.endswith('.py') else data

    def hook(path):
        full = os.path.abspath(path)
        if full == content or full.startswith(content + os.sep):
            return importlib.machinery.FileFinder(path, (FixingLoader, ['.py']))
        raise ImportError

    sys.path_hooks.insert(0, hook)
    sys.path_importer_cache.clear()


def pillow4_shapes(ImageDraw):
    """The pack's screens were made with Pillow 4, which drew a rectangle or an ellipse given with its corners in
    either order; Pillow 9 and later refuse one (ValueError: y1 must be greater than or equal to y0). The Elf's
    TFT draws its traction bar so whenever the value is negative. The corners are put in order first."""

    def ordered(xy):
        try:
            if len(xy) == 4 and all(isinstance(v, (int, float)) for v in xy):
                x0, y0, x1, y1 = xy
                return (min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1))
            if len(xy) == 2 and all(len(p) == 2 for p in xy):
                (x0, y0), (x1, y1) = xy
                return ((min(x0, x1), min(y0, y1)), (max(x0, x1), max(y0, y1)))
        except TypeError:
            pass
        return xy

    for name in ('rectangle', 'rounded_rectangle', 'ellipse', 'pieslice', 'chord', 'arc'):
        original = getattr(ImageDraw.ImageDraw, name, None)
        if original is None:
            continue

        def shape(self, xy, *args, _original=original, **kwargs):
            return _original(self, ordered(xy), *args, **kwargs)

        setattr(ImageDraw.ImageDraw, name, shape)


# --- the draw log (--draw-log) --------------------------------------------------------------------------------

DRAWN = {'log': None}


def plain(value):
    """A drawing call's argument as JSON: points and colours as lists, a font as its size, a picture its file."""
    if isinstance(value, (list, tuple)):
        return [plain(v) for v in value]
    if isinstance(value, (int, float, str, bool)) or value is None:
        return round(value, 2) if isinstance(value, float) else value
    if hasattr(value, 'size') and hasattr(value, 'getbbox') and not hasattr(value, 'mode'):
        return 'font %s' % value.size
    if hasattr(value, 'mode') and hasattr(value, 'size'):
        name = getattr(value, 'filename', '') or getattr(value, 'drawn_from', '')
        return 'image ' + (os.path.basename(name) if name else '%dx%d' % value.size)
    return repr(value)


def install_draw_log(Image, ImageDraw):
    """Each drawing call and paste noted in DRAWN['log'] while a screen refreshes."""
    for name in ('text', 'line', 'rectangle', 'rounded_rectangle', 'polygon', 'ellipse', 'point', 'arc',
                 'pieslice', 'chord', 'multiline_text'):
        original = getattr(ImageDraw.ImageDraw, name, None)
        if original is None:
            continue

        def call(self, *args, _original=original, _name=name, **kwargs):
            if DRAWN['log'] is not None and not getattr(self, 'noting', False):
                DRAWN['log'].append({'call': _name, 'args': plain(args),
                                     **{k: plain(v) for k, v in kwargs.items()}})
            # a call made by another (multiline_text's text) not noted again
            self.noting = True
            try:
                return _original(self, *args, **kwargs)
            finally:
                self.noting = False

        setattr(ImageDraw.ImageDraw, name, call)
    paste = Image.Image.paste

    def pasted(self, im, box=None, mask=None):
        if DRAWN['log'] is not None and hasattr(im, 'mode'):
            DRAWN['log'].append({'call': 'paste', 'image': plain(im), 'box': plain(box)})
        return paste(self, im, box, mask)

    Image.Image.paste = pasted
    # a copy keeps its picture's name
    copy = Image.Image.copy

    def copied(self):
        out = copy(self)
        out.drawn_from = getattr(self, 'filename', '') or getattr(self, 'drawn_from', '')
        return out

    Image.Image.copy = copied


class State(dict):
    """A refresh's dictionary: notes the keys read and written; a key not there fails, as in MaSzyna."""

    def __init__(self, values, notes):
        super().__init__(values)
        self.notes = notes

    def __getitem__(self, key):
        if dict.__contains__(self, key):
            self.notes['read'].add(key)
        else:
            self.notes['missing'].add(key)
        return dict.__getitem__(self, key)

    def get(self, key, default=None):
        if dict.__contains__(self, key):
            self.notes['read'].add(key)
        else:
            self.notes['missing'].add(key)
        return dict.get(self, key, default)

    def __contains__(self, key):
        self.notes['asked'].add(key)
        return dict.__contains__(self, key)

    def __setitem__(self, key, value):
        self.notes['written'].add(key)
        dict.__setitem__(self, key, value)


# --- the screens --------------------------------------------------------------------------------------------

class Screen:
    def __init__(self, entry, vehicle_dir):
        self.entry = entry
        script = entry['script']
        if '/' not in script:
            script = vehicle_dir + '/' + script  # MaSzyna: no path, the vehicle's folder (asBaseDir)
        self.script = script
        self.lookup_path = script[:script.rfind('/') + 1]
        self.class_name = script[script.rfind('/') + 1:]
        self.name = '%s-%s' % (entry['target'], self.class_name)
        self.updatetime = entry['updatetime'] / 1000.0
        self.renderer = None
        self.image = None
        self.errors = []
        self.touches = []
        self.next_refresh = 0.0
        self.notes = {'read': set(), 'written': set(), 'missing': set(), 'asked': set()}
        self.notes_since = {'read': set(), 'written': set(), 'missing': set(), 'asked': set()}
        self.notes_by_label = {}
        self.drawn = []

    def describe(self):
        return {'target': self.entry['target'], 'script': self.script, 'cab': self.entry['cab'],
                'updatetime_ms': self.entry['updatetime'], 'parameters': self.entry['parameters'],
                'size': list(self.image.size) if self.image is not None else None, 'errors': len(self.errors)}


def run(args):
    content = os.path.realpath(args.content)
    out = os.path.realpath(args.out)
    os.makedirs(out, exist_ok=True)
    with open(args.scenario, encoding='utf-8') as f:
        scenario = json.load(f)
    logfile = open(os.path.join(out, 'run.log'), 'w', encoding='utf-8')

    def log(text):
        logfile.write(text + '\n')
        logfile.flush()

    errorlog = open(os.path.join(out, 'errors.log'), 'w', encoding='utf-8')
    commandlog = open(os.path.join(out, 'commands.log'), 'w', encoding='utf-8')

    start = _datetime.datetime.fromisoformat('%s %s' % (scenario.get('date', '2026-06-15'),
                                                        scenario.get('clock', '12:00:00')))
    clock = Clock(start)
    install_clock(clock)
    # the scripts' user data (the logbook's journal: $XDG_DATA_HOME/MaSzyna, %APPDATA%\\MaSzyna) in the run's output,
    # or a folder kept across runs (--user-data), never the user's own
    user_data = os.path.realpath(args.user_data) if args.user_data else os.path.join(out, 'writes', 'user-data')
    os.makedirs(user_data, exist_ok=True)
    os.environ['XDG_DATA_HOME'] = user_data
    os.environ['APPDATA'] = user_data
    random.seed(scenario.get('seed', 0))
    real_open = install_writes_guard(content, out, log)
    os.chdir(content)
    sys.path.insert(0, '.')  # MaSzyna's "." on the path: `from scripts import ...`
    install_import_fixes(content)

    from PIL import Image, ImageDraw  # after the clock and the hooks
    if not args.strict_pillow:
        pillow4_shapes(ImageDraw)
    if args.draw_log:
        install_draw_log(Image, ImageDraw)

    namespace = {'__name__': '__main__', '__builtins__': builtins}
    base = os.path.realpath(args.base)
    with real_open(base, 'rb') as f:
        exec(compile(f.read(), base, 'exec'), namespace)
    on_disk = namespace.get('file_on_disk', lambda p: p)

    mmd = os.path.relpath(os.path.realpath(on_disk(args.mmd)), content)
    vehicle_dir = os.path.dirname(mmd).replace(os.sep, '/')
    with real_open(mmd, 'rb') as f:
        entries = read_screens(f.read().decode('latin-1'))
    if args.cab is not None:
        entries = [e for e in entries if e['cab'] in (0, args.cab)]
    for target, values_over in scenario.get('parameters', {}).items():  # the scenario's parameters over the .mmd's
        for entry in entries:
            if entry['target'] == target:
                entry['parameters'] = dict(entry['parameters'], **{k.lower(): str(v) for k, v in values_over.items()})
    screens, seen = [], set()
    for entry in entries:
        screen = Screen(entry, vehicle_dir)
        if screen.name in seen or (args.only and not any(o in screen.name for o in args.only)):
            continue
        seen.add(screen.name)
        screens.append(screen)

    for screen in screens:
        path = on_disk(screen.script + '.py')
        try:
            with real_open(path, 'rb') as f:
                source = f.read()
            if not args.no_fix:
                source = py3fix.fix(source)
            exec(compile(source, screen.script + '.py', 'exec'), namespace)
            screen.renderer = namespace[screen.class_name](screen.lookup_path)
            screen.renderer.manul_set_format('RGBA')
            log('loaded %s (%s, every %d ms)' % (screen.name, screen.script, screen.entry['updatetime']))
        except Exception:
            screen.errors.append(traceback.format_exc())
            errorlog.write('[load] %s\n%s\n' % (screen.name, screen.errors[-1]))
            log('FAILED to load %s' % screen.name)

    values = statemod.neutral()
    values.update(statemod.timetable(scenario.get('timetable')))
    values.update(scenario.get('state', {}))
    events = sorted(scenario.get('events', []), key=lambda e: e['at'])
    ramps = []
    frames = []
    step = float(scenario.get('step', 0.1))
    end = float(scenario.get('end', 60))
    label_previous = 'start'

    def save(screen, path):
        if screen.image is None:
            return
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with real_open(path, 'wb') as f:
            screen.image.save(f, 'PNG')

    def shot(label):
        nonlocal label_previous
        for screen in screens:
            save(screen, os.path.join(out, label, screen.name + '.png'))
            if args.draw_log:
                with real_open(os.path.join(out, label, screen.name + '.draw.json'), 'w', encoding='utf-8') as f:
                    json.dump(screen.drawn, f, indent=0, ensure_ascii=False)
            screen.notes_by_label[label] = {k: sorted(v) for k, v in screen.notes_since.items()}
            for v in screen.notes_since.values():
                v.clear()
        log('shot %s' % label)
        label_previous = label

    t = 0.0
    index = 0
    while t <= end + 1e-9:
        clock.set(t)
        values['hours'], values['minutes'], values['seconds'] = clock.now.hour, clock.now.minute, clock.now.second
        pending_shots = []
        while index < len(events) and events[index]['at'] <= t + 1e-9:
            event = events[index]
            index += 1
            for key, value in event.get('set', {}).items():
                values[key] = value
            # A key set, or ramped again, is no longer held by an earlier ramp (it holds its end value till then).
            changed = set(event.get('set', {})) | set(event.get('ramp', {}))
            ramps = [ramp for ramp in ramps if ramp[0] not in changed]
            for key in ([event['toggle']] if isinstance(event.get('toggle'), str) else event.get('toggle', [])):
                values[key] = not values[key]
            for key, spec in event.get('ramp', {}).items():
                ramps.append((key, t, t + spec[2], spec[0], spec[1]))
            if 'touch' in event:
                for screen in screens:
                    if screen.entry['target'] == event['touch']:
                        u, v = event['uv']
                        screen.touches.append((round(u * 255) / 255.0, round(v * 255) / 255.0))
            if 'frames' in event:
                frames.append((t, event['frames'].get('until', end), event['frames'].get('every', 1.0), 0.0,
                               event['frames'].get('screens')))
            if 'shot' in event:
                pending_shots.append(event['shot'])
            if 'note' in event:
                log('%.1f s: %s' % (t, event['note']))
        for key, t0, t1, v0, v1 in ramps:
            if t0 <= t:
                f = 1.0 if t1 <= t0 or t >= t1 else (t - t0) / (t1 - t0)
                values[key] = v0 + (v1 - v0) * f

        for screen in screens:
            if screen.renderer is None or t + 1e-9 < screen.next_refresh:
                continue
            screen.next_refresh += screen.updatetime
            notes = {'read': set(), 'written': set(), 'missing': set(), 'asked': set()}
            refresh = dict(screen.entry['parameters'])  # the parameters first, the train's state over them
            refresh.update(values)
            refresh['touches'] = list(screen.touches)
            screen.touches.clear()
            st = State(refresh, notes)
            DRAWN['log'] = [] if args.draw_log else None
            try:
                data = screen.renderer.render(st)
                w, h = screen.renderer.get_width(), screen.renderer.get_height()
                mode = screen.renderer.get_format()
                screen.image = Image.frombytes(mode, (w, h), data).transpose(Image.FLIP_TOP_BOTTOM)
                commands = screen.renderer.getCommands()
                for command in commands or []:
                    commandlog.write('%.1f %s %s\n' % (t, screen.name, command))
            except Exception:
                text = traceback.format_exc()
                if not screen.errors or screen.errors[-1] != text:  # once while it repeats; counted in screens.json
                    errorlog.write('[%.1f s] %s\n%s\n' % (t, screen.name, text))
                screen.errors.append(text)
            if DRAWN['log'] is not None:
                screen.drawn = DRAWN['log']
                DRAWN['log'] = None
            for k in notes:
                screen.notes[k] |= notes[k]
                screen.notes_since[k] |= notes[k]

        for i, (f0, f1, every, last, only) in enumerate(frames):
            if f0 <= t <= f1 + 1e-9 and (t - f0) + 1e-9 >= last:
                for screen in screens:
                    if only is None or screen.entry['target'] in only:
                        save(screen, os.path.join(out, 'frames', screen.name, '%06.1f.png' % t))
                frames[i] = (f0, f1, every, last + every, only)
        for label in pending_shots:
            shot(label)
        t = round(t + step, 6)

    with real_open(os.path.join(out, 'screens.json'), 'w', encoding='utf-8') as f:
        json.dump([s.describe() for s in screens], f, indent=1, ensure_ascii=False)
    with real_open(os.path.join(out, 'keys.json'), 'w', encoding='utf-8') as f:
        json.dump({s.name: {'all': {k: sorted(v) for k, v in s.notes.items()}, 'by_shot': s.notes_by_label}
                   for s in screens}, f, indent=1, ensure_ascii=False)
    failed = [s.name for s in screens if s.renderer is None]
    refreshes = ['%s %d' % (s.name, len(s.errors)) for s in screens if s.renderer is not None and s.errors]
    print('%d screens, %d failed to load%s; failed refreshes: %s; %s' % (
        len(screens), len(failed), (' (' + ', '.join(failed) + ')') if failed else '',
        ', '.join(refreshes) if refreshes else 'none', out))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--content', required=True, help="MaSzyna's game root")
    parser.add_argument('--mmd', required=True, help='the vehicle, relative to the game root')
    parser.add_argument('--scenario', required=True)
    parser.add_argument('--out', required=True)
    parser.add_argument('--base', default=os.path.expanduser(
        '~/NetBeansProjects/maszyna/staticFiles/python/local/abstractscreenrenderer.py'),
        help="MaSzyna's Python 3 base class [%(default)s]")
    parser.add_argument('--cab', type=int, help='only this cab\'s screens (and those before any cab)')
    parser.add_argument('--only', nargs='*', help='only screens whose name (target-script) holds one of these')
    parser.add_argument('--no-fix', action='store_true', help="read the scripts as they are, without py3fix's")
    parser.add_argument('--user-data', help="the scripts' user-data folder (the logbook's journal), to keep it "
                        "across runs [<out>/writes/user-data]")
    parser.add_argument('--draw-log', action='store_true',
                        help="at each shot, what each screen's last refresh drew (<label>/<screen>.draw.json)")
    parser.add_argument('--strict-pillow', action='store_true',
                        help="this Pillow's own rules: no Pillow 4 behaviour for shapes given with corners reversed")
    args = parser.parse_args()
    args.scenario = os.path.abspath(args.scenario)
    args.out = os.path.abspath(args.out)
    sys.exit(run(args))


if __name__ == '__main__':
    main()
