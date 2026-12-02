#!/usr/bin/env python3
"""
build.py - compile the RmlUi deployment files into a browser preview.

    nebula.rml + nebula.rcss + nebula.lua  -->  nebula_preview.html

The user's tool for their Nebula desktop (2026-12-01), kept with TSRE's copy
of it (task scripting 13): by default it reads appdata/0.7/ui/displays and
writes nebula_preview.html beside this file. What is TSRE's only (its tick,
the run's clock) sits between --@lua-only markers; rmlshim.js gives the
browser its own NowText.

* RML  -> HTML : <rml> -> <html>, mouse events -> pointer events (touch!),
                 self-closing tags expanded, dp -> px, Lua inline handlers
                 ('event:StopPropagation()') -> JS.
* RCSS -> CSS  : decorators -> background-image gradients, RmlUi tween names ->
                 cubic-bezier, RmlUi transition syntax -> CSS, font-effect ->
                 text-shadow, 'border: 1dp #fff' -> '1px solid #fff'.
* Lua  -> JS   : token-level transpiler for the Lua subset used by linux.lua
                 (see its header). It refuses constructs it can't map 1:1.

usage: python3 build.py [srcdir] [out.html] [name]   (name: nebula; linux for the original files)
"""
import os
import re
import sys

# ============================================================== Lua -> JS
TOKEN_RE = re.compile(r'''
   (?P<nl>\n)
  |(?P<ws>[ \t\r]+)
  |(?P<lcomment>--\[(?P<e1>=*)\[.*?\](?P=e1)\])
  |(?P<comment>--[^\n]*)
  |(?P<lstr>\[(?P<e2>=*)\[.*?\](?P=e2)\])
  |(?P<str>"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')
  |(?P<num>0[xX][0-9a-fA-F]+|\d+\.?\d*(?:[eE][+-]?\d+)?|\.\d+)
  |(?P<name>[A-Za-z_][A-Za-z0-9_]*)
  |(?P<op>\.\.\.|\.\.|==|~=|<=|>=|//|::|[-+*/%^#<>=(){}\[\];:,.])
''', re.S | re.X)

JS_RESERVED = set('''break case catch class const continue debugger default delete do else enum
export extends finally for function if import in instanceof new return super switch this throw
try typeof var void while with yield let static await arguments eval undefined NaN Infinity
window document'''.split())
LUA_ALLOWED_GLOBAL_COLLISIONS = {'event', 'return', 'break', 'true', 'false'}   # used as handler parameter name, on purpose


class LuaError(Exception):
    pass


def tokenize(src):
    pos, out, line = 0, [], 1
    while pos < len(src):
        m = TOKEN_RE.match(src, pos)
        if not m:
            raise LuaError('line %d: cannot tokenize %r' % (line, src[pos:pos + 20]))
        kind = m.lastgroup
        if kind in ('e1', 'e2'):
            kind = 'lcomment' if m.group('lcomment') else 'lstr'
        text = m.group(0)
        out.append((kind, text, line))
        line += text.count('\n')
        pos = m.end()
    return out


def js_string(tok):
    """Lua short string -> JS string (escapes are compatible for our subset)."""
    return re.sub(r'\bdp\b', 'px', tok)


def js_long_string(tok):
    m = re.match(r'\[(=*)\[(.*)\]\1\]$', tok, re.S)
    body = m.group(2)
    if body.startswith('\r\n'):
        body = body[2:]
    elif body.startswith('\n'):
        body = body[1:]
    body = body.replace('\\', '\\\\').replace('`', '\\`').replace('${', '\\${')
    return '`' + body + '`'


def split_top(s, sep=','):
    parts, depth, cur, q = [], 0, '', None
    for ch in s:
        if q:
            cur += ch
            if ch == q:
                q = None
            continue
        if ch in '"\'`':
            q = ch
        elif ch in '([{':
            depth += 1
        elif ch in ')]}':
            depth -= 1
        if ch == sep and depth == 0:
            parts.append(cur)
            cur = ''
        else:
            cur += ch
    parts.append(cur)
    return [p.strip() for p in parts]


def transpile_lua(src):
    # strip platform-only blocks
    src = re.sub(r'--@lua-only begin.*?--@lua-only end[^\n]*', '', src, flags=re.S)
    toks = tokenize(src)
    out = []
    blocks = []            # 'function' | 'if' | 'for' | 'while'
    brackets = []          # stack of '(' '{' '['  (+ 'fparams')
    func_pending = False
    for_start = None
    while_pending = False

    def nxt(i):
        j = i + 1
        while j < len(toks) and toks[j][0] in ('ws', 'nl', 'comment', 'lcomment'):
            j += 1
        return toks[j] if j < len(toks) else (None, None, None)

    i = 0
    while i < len(toks):
        kind, t, line = toks[i]
        if kind in ('ws', 'nl'):
            out.append(t)
        elif kind == 'comment':
            out.append('//' + t[2:])
        elif kind == 'lcomment':
            out.append('/*' + t.replace('*/', '* /') + '*/')
        elif kind == 'str':
            out.append(js_string(t))
        elif kind == 'lstr':
            out.append(js_long_string(t))
        elif kind == 'num':
            out.append(t)
        elif kind == 'name':
            if t == 'local':
                if nxt(i)[1] == 'function':
                    pass
                else:
                    out.append('let')
            elif t == 'function':
                out.append('function')
                func_pending = True
            elif t == 'if':
                out.append('if (')
                blocks.append('if')
            elif t == 'elseif':
                out.append('} else if (')
            elif t == 'then':
                out.append(') {')
            elif t == 'else':
                out.append('} else {')
            elif t == 'while':
                out.append('while (')
                blocks.append('while')
                while_pending = True
            elif t == 'for':
                for_start = len(out)
                out.append('for')
                blocks.append('for')
            elif t == 'do':
                if for_start is not None:
                    header = ''.join(out[for_start + 1:]).strip()
                    del out[for_start:]
                    m = re.match(r'([A-Za-z_]\w*)\s*=\s*(.*)$', header, re.S)
                    if not m:
                        raise LuaError('line %d: only numeric for-loops are supported' % line)
                    var = m.group(1)
                    parts = split_top(m.group(2))
                    if len(parts) == 2:
                        out.append('for (let %s = %s; %s <= %s; %s++) {' % (var, parts[0], var, parts[1], var))
                    elif len(parts) == 3:
                        out.append('for (let %s = %s; (%s) > 0 ? %s <= %s : %s >= %s; %s += %s) {'
                                   % (var, parts[0], parts[2], var, parts[1], var, parts[1], var, parts[2]))
                    else:
                        raise LuaError('line %d: bad for header' % line)
                    for_start = None
                elif while_pending:
                    out.append(') {')
                    while_pending = False
                else:
                    raise LuaError('line %d: bare do-blocks are not supported' % line)
            elif t == 'end':
                if not blocks:
                    raise LuaError('line %d: unbalanced end' % line)
                blocks.pop()
                out.append('}')
            elif t == 'nil':
                out.append('null')
            elif t == 'and':
                out.append('&&')
            elif t == 'or':
                out.append('||')
            elif t == 'not':
                out.append('!')
            elif t in ('repeat', 'until', 'goto', 'in'):
                raise LuaError('line %d: "%s" is not supported by the transpiler' % (line, t))
            elif t in ('pairs', 'ipairs', 'select', 'unpack', 'setmetatable'):
                raise LuaError('line %d: "%s" is not supported by the transpiler' % (line, t))
            else:
                if t in JS_RESERVED and t not in LUA_ALLOWED_GLOBAL_COLLISIONS:
                    raise LuaError('line %d: identifier "%s" collides with JS' % (line, t))
                out.append(t)
        elif kind == 'op':
            if t == '(':
                if func_pending:
                    brackets.append('fparams')
                    func_pending = False
                else:
                    brackets.append('(')
                out.append('(')
            elif t == ')':
                b = brackets.pop()
                if b == 'fparams':
                    out.append(') {')
                    blocks.append('function')
                else:
                    out.append(')')
            elif t in ('{', '['):
                brackets.append(t)
                out.append(t)
            elif t in ('}', ']'):
                brackets.pop()
                out.append(t)
            elif t == '=':
                out.append(':' if brackets and brackets[-1] == '{' else '=')
            elif t == '~=':
                out.append('!=')
            elif t == '..':
                out.append('+ "" +')
            elif t == ':':
                out.append('.')
            elif t in ('#', '^', '//', '...', '::'):
                raise LuaError('line %d: operator "%s" is not supported by the transpiler' % (line, t))
            elif t == ';':
                out.append(';' if not (brackets and brackets[-1] == '{') else ',')
            else:
                out.append(t)
        i += 1
    if blocks:
        raise LuaError('unclosed blocks at EOF: %r' % blocks)
    return ''.join(out)


# ============================================================ RCSS -> CSS
TWEENS = {
    'linear-in': 'linear', 'linear-out': 'linear', 'linear-in-out': 'linear',
    'quadratic-in': 'cubic-bezier(0.11,0,0.5,0)', 'quadratic-out': 'cubic-bezier(0.5,1,0.89,1)',
    'quadratic-in-out': 'cubic-bezier(0.45,0,0.55,1)',
    'cubic-in': 'cubic-bezier(0.32,0,0.67,0)', 'cubic-out': 'cubic-bezier(0.33,1,0.68,1)',
    'cubic-in-out': 'cubic-bezier(0.65,0,0.35,1)',
    'sine-in': 'cubic-bezier(0.12,0,0.39,0)', 'sine-out': 'cubic-bezier(0.61,1,0.88,1)',
    'sine-in-out': 'cubic-bezier(0.37,0,0.63,1)',
    'quartic-out': 'cubic-bezier(0.25,1,0.5,1)', 'exponential-out': 'cubic-bezier(0.16,1,0.3,1)',
    'back-out': 'cubic-bezier(0.34,1.56,0.64,1)', 'back-in-out': 'cubic-bezier(0.68,-0.6,0.32,1.6)',
}
FONTS = {
    'LatoLatin': 'LatoLatin, Lato, "Segoe UI", Roboto, Ubuntu, "Helvetica Neue", Arial, sans-serif',
    'DejaVu Sans Mono': '"DejaVu Sans Mono", "Ubuntu Mono", Menlo, Consolas, "Liberation Mono", monospace',
}


def conv_decl(prop, val):
    prop = prop.strip()
    val = val.strip()
    if prop == 'decorator':
        m = re.match(r'(vertical|horizontal)-gradient\(\s*(\S+)\s+(\S+)\s*\)$', val)
        if m:
            d = 'to bottom' if m.group(1) == 'vertical' else 'to right'
            return 'background-image: linear-gradient(%s, %s, %s)' % (d, m.group(2), m.group(3))
        if val == 'none':
            return 'background-image: none'
        raise ValueError('unsupported decorator: ' + val)
    if prop == 'font-effect':
        m = re.match(r'shadow\(\s*(\S+)\s+(\S+)\s+(\S+)\s*\)$', val)
        if m:
            return 'text-shadow: %s %s %s' % m.groups()
        raise ValueError('unsupported font-effect: ' + val)
    if prop == 'font-family':
        return 'font-family: ' + FONTS.get(val, val)
    if re.match(r'border(-top|-bottom|-left|-right)?$', prop):
        parts = val.split()
        if len(parts) == 2:
            return '%s: %s solid %s' % (prop, parts[0], parts[1])
    if prop == 'transition':
        toks = val.split()
        props, times, tween = [], [], 'ease'
        for tk in toks:
            if re.match(r'^[\d.]+m?s$', tk):
                times.append(tk)
            elif tk in TWEENS:
                tween = TWEENS[tk]
            else:
                props.append(tk)
        delay = (' ' + times[1]) if len(times) > 1 else ''
        return 'transition: ' + ', '.join('%s %s %s%s' % (p, times[0], tween, delay) for p in props)
    if prop == 'animation':
        return 'animation: ' + ' '.join(TWEENS.get(tk, tk) for tk in val.split())
    return '%s: %s' % (prop, val)


def rcss_to_css(src):
    src = re.sub(r'/\*.*?\*/', '', src, flags=re.S)
    src = re.sub(r'(\d)dp\b', r'\1px', src)
    out = []
    pos = 0
    # walk top-level blocks; @keyframes blocks contain nested blocks
    while True:
        m = re.compile(r'\s*([^{}]+?)\s*\{', re.S).match(src, pos)
        if not m:
            break
        sel = m.group(1).strip()
        start = m.end()
        depth, j = 1, start
        while depth:
            if src[j] == '{':
                depth += 1
            elif src[j] == '}':
                depth -= 1
            j += 1
        body = src[start:j - 1]
        pos = j
        if 'scrollbar' in sel or 'sliderbar' in sel:
            continue
        if sel.startswith('@keyframes'):
            inner = re.sub(r'([^{}]+)\{([^{}]*)\}',
                           lambda mm: '%s { %s }' % (mm.group(1).strip(), conv_body(mm.group(2))), body)
            out.append('%s {\n  %s\n}' % (sel, inner.strip()))
        else:
            out.append('%s { %s }' % (sel, conv_body(body)))
    return '\n'.join(out)


def conv_body(body):
    decls = []
    for d in body.split(';'):
        if ':' not in d:
            continue
        p, v = d.split(':', 1)
        decls.append(conv_decl(p, v) + ';')
    return ' '.join(decls)


HTML_BASE_CSS = '''
html, body { margin: 0; padding: 0; overflow: hidden; }
html { height: 100%; }
body { -webkit-user-select: none; user-select: none; touch-action: none; -webkit-tap-highlight-color: transparent; }
* { -webkit-font-smoothing: antialiased; }
input { border: 0; outline: 0; background: transparent; padding: 0; margin: 0; caret-color: #fff; }
.term-out::-webkit-scrollbar, .fgrid::-webkit-scrollbar, .ebody::-webkit-scrollbar, .spanel::-webkit-scrollbar { width: 6px; }
.term-out::-webkit-scrollbar-thumb, .fgrid::-webkit-scrollbar-thumb, .ebody::-webkit-scrollbar-thumb, .spanel::-webkit-scrollbar-thumb { background: #ffffff26; border-radius: 3px; }
'''

# ============================================================ RML -> HTML
VOID = {'input', 'br', 'img', 'hr', 'meta', 'link'}


def lua_handler_to_js(code):
    code = re.sub(r'\belement\b', 'this', code)
    code = re.sub(r'(\w):(\w)', r'\1.\2', code)
    return code


def rml_to_html(rml, css, js):
    html = re.sub(r'(\d)dp\b', r'\1px', rml)
    html = re.sub(r'<rml>', '<!DOCTYPE html>\n<!-- generated by build.py from linux.rml / linux.rcss / linux.lua - do not edit -->\n<html lang="en">', html)
    html = html.replace('</rml>', '</html>')
    html = re.sub(r'<link\s+type="text/rcss"[^>]*/>',
                  '<meta charset="utf-8">\n\t<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">\n'
                  '\t<style>' + HTML_BASE_CSS + css + '\n\t</style>', html)
    html = re.sub(r'<script\s+src="[^"]+\.lua"\s*>\s*</script>', lambda m: '<script>\n' + js + '\n</script>', html)
    html = re.sub(r'\bonmouse(down|up|move|over|out)=', r'onpointer\1=', html)
    html = re.sub(r'(\son\w+=")([^"]*)(")', lambda m: m.group(1) + lua_handler_to_js(m.group(2)) + m.group(3), html)
    html = re.sub(r'<(\w+)([^<>]*?)\s*/>',
                  lambda m: m.group(0) if m.group(1).lower() in VOID else '<%s%s></%s>' % (m.group(1), m.group(2), m.group(1)),
                  html)
    return html


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, '..', '..', 'appdata', '0.7', 'ui', 'displays')
    dst = sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, 'nebula_preview.html')
    name = sys.argv[3] if len(sys.argv) > 3 else 'nebula'
    read = lambda n: open(os.path.join(src, n), encoding='utf-8').read()
    css = rcss_to_css(read(name + '.rcss'))
    shim = open(os.path.join(here, 'rmlshim.js'), encoding='utf-8').read()
    js = shim + '\n// ---------------- transpiled from %s.lua ----------------\n' % name + transpile_lua(read(name + '.lua'))
    html = rml_to_html(read(name + '.rml'), css, js)
    with open(dst, 'w', encoding='utf-8') as f:
        f.write(html)
    print('wrote', dst, '(%d KB)' % (len(html) // 1024))


if __name__ == '__main__':
    main()
