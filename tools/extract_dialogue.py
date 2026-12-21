#!/usr/bin/env python3
"""Extract dialogue records (0xA2 blocks) from the SLPS-01787 Japanese ISO and
the Cabal Translations 1.2.2 English ISO, mirroring host.cpp semantics.

Outputs work/dialogue.jsonl, one JSON object per unique JP payload hash:
  id       sha256 hex of the JP dialogue payload (the key used by lines.json)
  files    list of "file@offset" where the JP record occurs
  jp       JP text, cp932-decoded, CRLF normalised to \n
  jp_raw   payload hex
  en_raw   paired EN payload hex (from the same offset in the shared S/* file), if any
  en_has_name   true if the EN record contains the 0x0F {name} token
"""
import hashlib, json, os, sys, collections

WORD = lambda b, i: b[i] | (b[i+1] << 8) | (b[i+2] << 16) | (b[i+3] << 24)
GEN = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "..",
                   "London-Seirei-Tanteidan-Recompiled", "build-linux", "private", "generated")
GEN = os.path.normpath(GEN)


def load(iso, jsonp):
    files = json.load(open(jsonp, encoding="utf-8"))["files"]
    return files, open(iso, "rb").read()


def jp_clean(payload):
    try:
        t = payload.decode("cp932")
    except UnicodeDecodeError:
        return None
    if not t:
        return None
    good = sum(1 for ch in t if ("\u3040" <= ch <= "\u30ff") or ("\u4e00" <= ch <= "\u9fff")
               or ch in "　、。！？「」『』…―～・（）\n\r ")
    if good < 0.7 * len(t):
        return None
    return t.replace("\r\n", "\n").replace("\r", "\n")


def en_plausible(payload):
    z = payload.find(b"\x00")
    q = payload if z < 0 else payload[:z]
    if not q:
        return None
    for c in q:
        if c in (0x0A, 0x0D, 0x0F) or 0x10 <= c <= 0x15 or 0x20 <= c <= 0x7E or c in (0x60, 0x7F, 0x80) or c >= 0x81:
            continue
        return None
    return q


def main():
    jf, ji = load(os.path.join(GEN, "..", "original.iso"), os.path.join(GEN, "disc.json"))
    ef, ei = load(os.path.join(GEN, "english", "disc.iso"), os.path.join(GEN, "english", "disc.json"))
    recs = {}
    # Keep autonomous dialogue batch indices stable. Script UI includes
    # control bytes and short labels rejected by the dialogue heuristics.
    ui = {}
    dup_conflicts = 0
    for name, entry in jf.items():
        if not name.startswith("S/") or name not in ef or ef[name] != entry:
            continue
        size = entry[1]
        if size > 1024 * 2048:
            continue
        lba = entry[0]
        blen = ((size + 2047) // 2048) * 2048
        a = ji[lba * 2048:lba * 2048 + blen]
        b = ei[lba * 2048:lba * 2048 + blen]
        i = 0
        while True:
            i = a.find(b"\xa2", i)
            if i < 0 or i + 12 > size:
                break
            mode = a[i+1]
            if mode > 4:
                i += 1
                continue
            n = WORD(a, i+4) & 0xFFFF
            if (n < 4 or n > 2048 or i + n + 12 > size or a[i+10+n] != 0 or a[i+11+n] != 10
                    or b[i:i+2] != a[i:i+2] or b[i+4:i+6] != a[i+4:i+6]):
                i += 1
                continue
            jp = a[i+10:i+10+n]
            en = b[i+10:i+10+n]
            if mode >= 2 or b'/s' in jp:
                try:
                    text = jp.decode('cp932').replace('\r\n', '\n')
                except UnicodeDecodeError:
                    i += 1
                    continue
                raw = en.rstrip(b'\0')
                if raw and b'\0' not in raw and b'\0' not in jp:
                    rid = hashlib.sha256(jp).hexdigest()
                    key = (rid, raw)
                    record = ui.setdefault(key, dict(id=rid, files=[], mode=mode, jp=text,
                        jp_raw=jp.hex(), en_raw=en.hex(), en_has_name='/n' in text and 15 in raw))
                    record['files'].append(f'{name}@{i:#x}')
                i += 1
                continue
            t = jp_clean(jp)
            e = en_plausible(en)
            if t is not None and e is not None:
                rid = hashlib.sha256(jp).hexdigest()
                r = recs.get(rid)
                if r is None:
                    recs[rid] = {
                        "id": rid, "files": [name], "jp": t, "jp_raw": jp.hex(),
                        "en_raw": en.hex(), "en_has_name": 0x0F in e,
                    }
                else:
                    if name not in r["files"]:
                        r["files"].append(name)
                    if r["en_raw"] != en.hex() and r["en_raw"]:
                        dup_conflicts += 1
            i += 1
    out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "work")
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'script_ui.jsonl'), 'w', encoding='utf-8') as f:
        for r in ui.values():
            print(json.dumps(r, ensure_ascii=False), file=f)
    print('script UI pairs:', len(ui))
    with open(os.path.join(out, "dialogue.jsonl"), "w", encoding="utf-8") as f:
        for r in recs.values():
            f.write(json.dumps(r, ensure_ascii=False) + "\n")
    print("unique dialogue ids:", len(recs), "en-conflicts:", dup_conflicts)
    print("with en pair:", sum(1 for r in recs.values() if r["en_raw"]))
    print("has {name}:", sum(1 for r in recs.values() if r["en_has_name"]))
    lens = collections.Counter(min(len(r["jp"]), 120) // 20 for r in recs.values())
    print("length buckets (x20 chars):", sorted(lens.items()))
    byfile = collections.Counter(r["files"][0] for r in recs.values())
    print("first file of each id:", byfile.most_common(30))


if __name__ == "__main__":
    main()
