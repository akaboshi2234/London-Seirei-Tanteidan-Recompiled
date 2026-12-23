#!/usr/bin/env python3
"""Aggregate a tools/dev/profile_module.cpp dump into functions/source lines.

Usage: python3 tools/dev/profile_lines.py DUMP MODULE_SO [TOP] [MATCH_SUFFIX]

MODULE_SO is the exact library file loaded during the run (offsets in the dump
are relative to its dladdr base). Build it with -g to resolve source lines;
without -g addr2line still reports function symbols from the symtab. If the
debug file has a different file name than the loaded library, pass the loaded
name as MATCH_SUFFIX (default: basename of MODULE_SO).
"""
import collections
import subprocess
import sys

dump_path, so_path = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 30
match = sys.argv[4] if len(sys.argv) > 4 else so_path.rsplit("/", 1)[-1]

offsets = collections.Counter()
other = 0
for line in open(dump_path):
    path, off = line.rsplit(None, 1)
    if path.endswith(match):
        offsets[int(off, 16)] += 1
    else:
        other += 1

resolved = {}
uniq = sorted(offsets)
if uniq:
    out = subprocess.run(
        ["addr2line", "-f", "-C", "-e", so_path] + [hex(x) for x in uniq],
        capture_output=True, text=True,
    ).stdout.splitlines()
    for i, x in enumerate(uniq):
        fn = out[2 * i] if 2 * i < len(out) else "?"
        loc = out[2 * i + 1] if 2 * i + 1 < len(out) else "?"
        resolved[x] = (fn, loc.rsplit("/", 1)[-1])

total = sum(offsets.values()) + other
by_fn = collections.Counter()
by_line = collections.Counter()
for x, n in offsets.items():
    fn, loc = resolved[x]
    by_fn[fn] += n
    by_line[(loc, fn)] += n

print(f"module samples: {sum(offsets.values())}  other modules: {other}  total: {total}")
print("--- by function ---")
for fn, n in by_fn.most_common(top):
    print(f"{100.0*n/max(1,total):6.2f}% {n:6d} {fn}")
print("--- by source line ---")
for (loc, fn), n in by_line.most_common(top):
    print(f"{100.0*n/max(1,total):6.2f}% {n:6d} {loc:24s} {fn}")
