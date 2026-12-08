"""Compare two simulated installs built from layered folders.

Usage:
  python -I compare_routes.py --a LAYER [LAYER ...] --b LAYER [LAYER ...] [--tsv out.tsv]

Each LAYER is a folder of files laid out relative to the game's install root,
optionally followed by '|PREFIX' to strip a leading path component, e.g.
  "C:/x/module_out|Program_Executable_Files/"
Later layers overwrite earlier ones (paths compared case-insensitively), the
way patches overwrite an install. Prints a summary by folder and optionally
writes every difference to a TSV.

Example used on 2026-12-06 (route A = original disc, route B = DotP):
  --a extracted p11 p125 "ml/module_out|Program_Executable_Files/" "ml/ml13_out|Program_Executable_Files/"
  --b "dotp_out|Program Executable Files/" "ml/ml13_out|Program_Executable_Files/"
"""
import collections, hashlib, os, sys

def layer(spec):
    root, _, prefix = spec.partition('|')
    m = {}
    for dp, dn, fn in os.walk(root):
        for f in fn:
            full = os.path.join(dp, f)
            rel = os.path.relpath(full, root).replace(os.sep, '/')
            if prefix and rel.lower().startswith(prefix.lower()):
                rel = rel[len(prefix):]
            m[rel.lower()] = full
    return m

def build(specs):
    state = {}
    for s in specs:
        state.update(layer(s))
    return state

def digest(p):
    h = hashlib.md5()
    with open(p, 'rb') as fh:
        for c in iter(lambda: fh.read(1 << 20), b''):
            h.update(c)
    return h.hexdigest()

def args_after(flag):
    a = sys.argv
    i = a.index(flag) + 1
    out = []
    while i < len(a) and not a[i].startswith('--'):
        out.append(a[i]); i += 1
    return out

def by_dir(keys):
    c = collections.Counter(k.rsplit('/', 1)[0] if '/' in k else '(root)' for k in keys)
    return ', '.join(f'{d}:{n}' for d, n in sorted(c.items()))

def main():
    A, B = build(args_after('--a')), build(args_after('--b'))
    same, diff, only_a, only_b = [], [], [], []
    for k in sorted(set(A) | set(B)):
        if k in A and k in B:
            eq = os.path.getsize(A[k]) == os.path.getsize(B[k]) and digest(A[k]) == digest(B[k])
            (same if eq else diff).append(k)
        elif k in A:
            only_a.append(k)
        else:
            only_b.append(k)
    print(f'A files: {len(A)}   B files: {len(B)}')
    print(f'identical: {len(same)}')
    print(f'different: {len(diff)}  [{by_dir(diff)}]')
    print(f'only in A: {len(only_a)}  [{by_dir(only_a)}]')
    print(f'only in B: {len(only_b)}  [{by_dir(only_b)}]')
    if '--tsv' in sys.argv:
        with open(args_after('--tsv')[0], 'w') as o:
            for tag, keys in (('DIFF', diff), ('ONLY_A', only_a), ('ONLY_B', only_b)):
                for k in keys:
                    sa = os.path.getsize(A[k]) if k in A else ''
                    sb = os.path.getsize(B[k]) if k in B else ''
                    o.write(f'{tag}\t{k}\t{sa}\t{sb}\n')

if __name__ == '__main__':
    main()
