"""testrename.py MAP: the map's renames in the unit tests and fuzz harnesses (every name, types too)."""
import glob, re, sys
m = {}
for l in open(sys.argv[1]):
    p = l.split()
    if len(p) == 2:
        m[p[0]] = p[1]
rx = re.compile(r'(?<![\w.:>])(' + '|'.join(map(re.escape, sorted(m, key=len, reverse=True))) + r')\b')
for path in glob.glob('src/test/common/*.[ch]*') + glob.glob('src/test/port/*.[ch]*') + glob.glob('src/test/fuzz/*.[ch]*'):
    s = open(path, errors='surrogateescape').read()
    out = []
    for line in s.split('\n'):
        if line.lstrip().startswith('#'):
            out.append(line)
        else:
            # not inside string literals
            parts = re.split(r'("(?:\\.|[^"\\])*")', line)
            out.append(''.join(x if x.startswith('"') else rx.sub(lambda g: m[g[1]], x) for x in parts))
    n = '\n'.join(out)
    if n != s:
        open(path, 'w', errors='surrogateescape').write(n)
