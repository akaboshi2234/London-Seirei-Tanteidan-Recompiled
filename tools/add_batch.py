#!/usr/bin/env python3
"""Merge a translation batch into work/translations/batch_001.json.

Usage: add_batch.py incoming.json [--ids] [--replace]
incoming.json: {id_or_prefix: "texto pt-BR", ...}. Keys shorter than 64 chars
are treated as unique id prefixes. Text is normalised (CRLF -> \n, U+3000 -> space).
If the same id already has a translation, it is kept unless --replace is passed.
"""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, "work")
TARGET = os.path.join(WORK, "translations", "batch_001.json")


def norm(t):
    t = t.replace("\r\n", "\n").replace("\r", "\n").replace("\u3000", " ")
    while "  " in t:
        t = t.replace("  ", " ")
    lines = [ln.strip() for ln in t.split("\n")]
    return "\n".join(lines).strip()


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    incoming = json.load(open(sys.argv[1], encoding="utf-8"))
    replace = "--replace" in sys.argv
    recs = {}
    for line in open(os.path.join(WORK, "dialogue.jsonl"), encoding="utf-8"):
        r = json.loads(line)
        recs[r["id"]] = r
    os.makedirs(os.path.dirname(TARGET), exist_ok=True)
    cur = json.load(open(TARGET, encoding="utf-8")) if os.path.exists(TARGET) else {}
    added = replaced = skipped = 0
    errors = []
    for key, text in incoming.items():
        matches = [i for i in recs if i.startswith(key)]
        if len(matches) != 1:
            errors.append("ambiguous/unknown key %s (%d matches)" % (key, len(matches)))
            continue
        rid = matches[0]
        pt = norm(text)
        if not pt:
            errors.append("empty translation for %s" % key)
            continue
        if rid in cur and not replace:
            skipped += 1
            continue
        if rid in cur:
            replaced += 1
        else:
            added += 1
        cur[rid] = pt
    if not errors:
        json.dump(cur, open(TARGET, "w", encoding="utf-8"), ensure_ascii=False, indent=0, sort_keys=True)
    print("added=%d replaced=%d skipped=%d total=%d errors=%d" % (added, replaced, skipped, len(cur), len(errors)))
    for e in errors[:30]:
        print("ERROR:", e)
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
