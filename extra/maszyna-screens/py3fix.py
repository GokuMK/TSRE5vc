"""Makes a Python 2 screen script readable by Python 3: MaSzyna's own build runs Python 3.14 and the pack's
screens partly fail there (36 of 145 files in the 2025-12 pack).

    python3 -I py3fix.py <source.py> <target.py>

or, from the harness, fix(bytes) -> bytes. Two fixes, the ones the pack's screens fail on:
- leading tabs expanded to 8 columns, as Python 2 read them (Python 3 refuses tabs mixed with spaces);
- `from sys import maxint` read as `sys.maxsize`.
The bytes are kept otherwise (the files mix UTF-8, with or without a byte order mark, and Windows-1250).
Python 2's `print x` (six LED signs) is not fixed.
"""
import re
import sys


def fix(data):
    lines = data.split(b'\n')
    out = []
    for line in lines:
        body = line.lstrip(b' \t')
        indent = line[:len(line) - len(body)]
        if b'\t' in indent:
            indent = indent.expandtabs(8)
        out.append(indent + body)
    data = b'\n'.join(out)
    return re.sub(rb'from sys import maxint\b', b'from sys import maxsize as maxint', data)


if __name__ == '__main__':
    source, target = sys.argv[1], sys.argv[2]
    with open(source, 'rb') as f:
        data = f.read()
    with open(target, 'wb') as f:
        f.write(fix(data))
