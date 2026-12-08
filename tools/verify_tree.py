"""Compare a directory tree with a sha1sum listing taken from the disc.

Usage: python -I verify_tree.py disc_sha1.txt <root>
The listing has lines like '<sha1> *./AutoPlay/INTRO.AVI' or '<sha1>  ./...'.
"""
import hashlib, os, sys

listing, root = sys.argv[1], sys.argv[2]
expected = {}
for line in open(listing, encoding='utf-8'):
    h, p = line.rstrip('\n').split(' ', 1)
    p = p.lstrip(' *')
    if p.startswith('./'):
        p = p[2:]
    expected[p.lower()] = (p, h)

found = {}
for dp, dn, fn in os.walk(root):
    for f in fn:
        full = os.path.join(dp, f)
        rel = os.path.relpath(full, root).replace(os.sep, '/')
        found[rel.lower()] = full

ok = bad = 0
for key, (p, h) in sorted(expected.items()):
    if key not in found:
        print('MISSING ', p); bad += 1; continue
    d = hashlib.sha1()
    with open(found[key], 'rb') as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b''):
            d.update(chunk)
    if d.hexdigest() == h:
        ok += 1
    else:
        print('MISMATCH', p); bad += 1
extra = sorted(set(found) - set(expected))
for e in extra:
    print('EXTRA   ', e)
print(f'{ok} files match, {bad} missing or different, {len(extra)} extra')
