"""frame-log-stats.py <frames.csv> [log.txt] [--skip=N] [--all]: a frame log's
summary (TSRE_FRAME_LOG; scripts/null-measure.sh writes one): the paint's
time and its sections, draws by phase, the frames that loaded world and
terrain tiles, slow frames. With log.txt, its "World tile" lines (read on
the main thread or on the worker, and the objects made).

Frames: the moving ones (the camera's speed over 0.5 m/s) when there are
any, else all; --all takes all; --skip=N leaves out the first N lines."""
import csv
import re
import statistics
import sys


def pct(values, p):
    v = sorted(values)
    return v[min(len(v) - 1, int(p / 100.0 * len(v)))] if v else float('nan')


def describe(name, values, unit='ms'):
    if not values:
        print('%-22s none' % name)
        return
    print('%-22s n %6d  median %8.2f  mean %8.2f  p90 %8.2f  p99 %8.2f  max %8.2f %s' % (
        name, len(values), statistics.median(values), statistics.fmean(values), pct(values, 90),
        pct(values, 99), max(values), unit))


def num(row, key):
    try:
        return float(row.get(key) or 0.0)
    except ValueError:
        return 0.0


args = [a for a in sys.argv[1:] if not a.startswith('--')]
skip = int(next((a.split('=')[1] for a in sys.argv[1:] if a.startswith('--skip=')), '0'))
take_all = '--all' in sys.argv
if not args:
    print(__doc__)
    sys.exit(2)

with open(args[0], newline='') as f:
    rows = list(csv.DictReader(f))[skip:]
moving = [r for r in rows if num(r, 'speed_mps') > 0.5]
frames = rows if take_all or not moving else moving
print('%s: %d lines, %d moving; summary of %s frames (%d)' % (
    args[0], len(rows), len(moving), 'all' if frames is rows else 'the moving', len(frames)))

describe('paint', [num(r, 'paint_ms') for r in frames])
sections = ('whole_view', 'gather', 'shadows', 'enclosure', 'environment', 'views', 'scene', 'overlay', 'finish')
# The paint's marked sections (the capture harness's settle frames are not
# marked as a frame: their paint column is not the paint's).
describe('sections (cpu)', [sum(num(r, s + '_ms') for s in sections) for r in frames])
describe('interval', [num(r, 'interval_ms') for r in frames])
for section in ('gather', 'shadows', 'enclosure', 'environment', 'views', 'scene', 'finish', 'other'):
    describe('  ' + section, [num(r, section + '_ms') for r in frames])
if frames and 'draws' in frames[0]:
    for key in ('draws', 'draws_shadow', 'draws_environment', 'draws_reflection', 'draws_views',
                'draws_view', 'env_terrain', 'env_world', 'env_trains', 'env_cells', 'refl_terrain',
                'refl_world', 'refl_trains', 'refl_cells'):
        if key in frames[0]:
            describe(key, [num(r, key) for r in frames if r.get(key)], '')

if frames and 'cells_ms' in frames[0]:
    # World cells' main-thread time (task renderer 55): every frame, and the
    # frames over 1 ms.
    cells = [num(r, 'cells_ms') for r in frames]
    describe('cells_ms', cells)
    print('cells: %.1f ms on the main thread in all, %d frames over 1 ms, %d over 4 ms' % (
        sum(cells), sum(1 for c in cells if c > 1.0), sum(1 for c in cells if c > 4.0)))

for kind in ('world', 'terrain'):
    loading = [r for r in frames if num(r, kind + '_tiles') > 0]
    tiles = sum(num(r, kind + '_tiles') for r in loading)
    print('%s tiles: %d in %d frames, %.1f ms on the main thread in all' % (
        kind, tiles, len(loading), sum(num(r, kind + '_tile_ms') for r in loading)))
    describe('  their frames\' paint', [num(r, 'paint_ms') for r in loading])
    describe('  their ' + kind + '_tile_ms', [num(r, kind + '_tile_ms') for r in loading])

paints = [num(r, 'paint_ms') for r in frames]
print('slow paints: ' + ', '.join('>%d ms %d' % (limit, sum(1 for p in paints if p > limit))
                                  for limit in (50, 80, 100, 200)))
worst = sorted(frames, key=lambda r: -num(r, 'paint_ms'))[:8]
print('slowest: ' + '; '.join('%.0f ms (gather %.0f, world tiles %d %.0f ms, terrain %d %.0f ms)' % (
    num(r, 'paint_ms'), num(r, 'gather_ms'), num(r, 'world_tiles'), num(r, 'world_tile_ms'),
    num(r, 'terrain_tiles'), num(r, 'terrain_tile_ms')) for r in worst))

if len(args) > 1:
    pattern = re.compile(r'World tile (-?\d+) (-?\d+) : (\d+) objects, read in (\d+) ms(?: on the worker)?, made in (\d+) ms')
    read = made = objects = count = 0
    slowest = []
    with open(args[1], encoding='utf-8', errors='replace') as f:
        for line in f:
            m = pattern.search(line)
            if not m:
                continue
            count += 1
            objects += int(m.group(3))
            read += int(m.group(4))
            made += int(m.group(5))
            slowest.append((int(m.group(4)) + int(m.group(5)), line.strip()[-110:]))
    print('log: %d world tiles, %d objects, read %d ms, made %d ms' % (count, objects, read, made))
    for _, line in sorted(slowest, reverse=True)[:5]:
        print('  ' + line)
