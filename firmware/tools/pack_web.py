"""Puts the two builds of the panel (tools/build_web.sh) into the demo page, in place of the ones there.
Usage: pack_web.py page.html wasm.js plain.js"""
import re
import sys

page, *builds = sys.argv[1:]
s = open(page, encoding='utf-8', newline='').read()
for name, path in zip(('TCommPanel', 'TCommPanelJS'), builds):
    js = open(path, encoding='utf-8').read()
    if '</script' in js.lower() or '\0' in js or f'var {name}=' not in js:
        sys.exit(f'{path}: not a build of {name} that can sit in a page')
    pat = re.compile(r'<script>var ' + name + r'=.*?</script>', re.S)
    if len(pat.findall(s)) != 1:
        sys.exit(f'{page}: {name} should be there once')
    s = pat.sub(lambda _: '<script>' + js + '</script>', s)
open(page, 'w', encoding='utf-8', newline='').write(s)
print(f'{page}: {len(s)} characters')
