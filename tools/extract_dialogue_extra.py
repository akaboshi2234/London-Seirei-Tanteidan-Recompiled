#!/usr/bin/env python3
"""Extract the A2 mode 0/1 dialogue records that the main extractor index skips.

tools/extract_dialogue.py only keeps blocks whose English payload passes
en_plausible().  The Cabal Translations 1.2.2 patch encodes the English text
with a small dictionary (leads 0x10-0x15 + one arbitrary data byte, and the
record bytes themselves may contain single-byte font/glyph codes < 0x20), so
en_plausible() rejects ~3,765 real dialogue records that exist in both discs
with a valid JP payload and a paired English block.  They never entered
work/dialogue.jsonl or the translation batches and stay English in game.

This tool writes two NEW files and never modifies work/dialogue.jsonl or
work/script_ui.jsonl (so the autonomous dialogue batch numbering stays intact):

- work/dialogue_extra.jsonl: the records outside the chief extractor index.
  Records use the same key space: id = sha256 of the Japanese payload; en_raw
  is the exact English payload bytes (dictionary codes and glyph codes kept as
  opaque DATA, never interpreted as controls) and is what the static package
  entry matches in RAM.
- work/dialogue_variants.jsonl: for ids already indexed in dialogue.jsonl or
  script_ui.jsonl, the extra English block variants found at other locations
  (same JP payload, different English bytes). build_package.py emits a static
  entry for each missing variant with the record's existing pt-BR text.

Only mode 0/1 blocks are considered here; modes >=2 and /s choices already go
to work/script_ui.jsonl.  Single-glyph blocks (payload < 4 bytes) stay out of
the index, matching the main extractor.

The `en_text` field is a human-readable decoding of the fan-patch English text
for translation reference only.  Decoder facts: FNT offset 0x11e0 holds 6
token banks of 0x800 bytes, 8-byte entry per index (lead 0x10-0x15 selects
the bank, the next byte is the index as DATA); the English CODE.TBL maps
single-byte codes 0x20..0xFF to glyphs in the 12x12 FNT atlas; 0x81..0xEF are
lowercase bigrams, 0xf0..0xf8 are word-final letters with a trailing space,
0xf9..0xff are word-initial letters with a leading space (and the duplicates
f1/fd = s, f2/f9 = t are the final/initial forms), 0x60 = "...", 0x7f = ". ",
0x80 = ", ".  See docs/PTBR.md.
"""
import hashlib, json, os, sys

WORD = lambda b, i: b[i] | (b[i + 1] << 8) | (b[i + 2] << 16) | (b[i + 3] << 24)
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.normpath(os.path.join(ROOT, "..", "London-Seirei-Tanteidan-Recompiled",
                                    "build-linux", "private", "generated"))

GLYPHS = {
    0x60: "...", 0x7F: ". ", 0x80: ", ",
    0x81: "th", 0x82: "he", 0x83: "in", 0x84: "er", 0x85: "an", 0x86: "re",
    0x87: "on", 0x88: "at", 0x89: "en", 0x8A: "nd", 0x8B: "ti", 0x8C: "es",
    0x8D: "or", 0x8E: "te", 0x8F: "of", 0x90: "ed", 0x91: "is", 0x92: "it",
    0x93: "al", 0x94: "ar", 0x95: "st", 0x96: "to", 0x97: "nt", 0x98: "ng",
    0x99: "se", 0x9A: "ha", 0x9B: "as", 0x9C: "ou", 0x9D: "io", 0x9E: "le",
    0x9F: "ve", 0xA0: "co", 0xA1: "me", 0xA2: "de", 0xA3: "hi", 0xA4: "ri",
    0xA5: "ro", 0xA6: "ic", 0xA7: "ne", 0xA8: "ea", 0xA9: "ra", 0xAA: "ce",
    0xAB: "li", 0xAC: "ch", 0xAD: "ll", 0xAE: "be", 0xAF: "ma", 0xB0: "si",
    0xB1: "om", 0xB2: "ur", 0xB3: "ca", 0xB4: "el", 0xB5: "ta", 0xB6: "la",
    0xB7: "ns", 0xB8: "di", 0xB9: "fo", 0xBA: "ho", 0xBB: "pe", 0xBC: "ec",
    0xBD: "pr", 0xBE: "no", 0xBF: "ct", 0xC0: "us", 0xC1: "ac", 0xC2: "ot",
    0xC3: "il", 0xC4: "tr", 0xC5: "ly", 0xC6: "nc", 0xC7: "et", 0xC8: "ut",
    0xC9: "ss", 0xCA: "so", 0xCB: "rs", 0xCC: "un", 0xCD: "lo", 0xCE: "ge",
    0xCF: "ie", 0xD0: "ee", 0xD1: "wi", 0xD2: "em", 0xD3: "ad", 0xD4: "ol",
    0xD5: "rt", 0xD6: "po", 0xD7: "na", 0xD8: "ul", 0xD9: "ni", 0xDA: "ts",
    0xDB: "mo", 0xDC: "pa", 0xDD: "im", 0xDE: "mi", 0xDF: "ai", 0xE0: "sh",
    0xE1: "ir", 0xE2: "su", 0xE3: "id", 0xE4: "os", 0xE5: "iv", 0xE6: "ia",
    0xE7: "am", 0xE8: "fi", 0xE9: "ci", 0xEA: "yi", 0xEB: "pl", 0xEC: "ig",
    0xED: "tu", 0xEE: "ev", 0xEF: "ld",
    0xF0: "e ", 0xF1: "s ", 0xF2: "t ", 0xF3: "d ", 0xF4: "n ", 0xF5: "r ",
    0xF6: "y ", 0xF7: "f ", 0xF8: "l ",
    0xF9: " t", 0xFA: " a", 0xFB: " o", 0xFC: " i", 0xFD: " s", 0xFE: " c",
    0xFF: " b",
}
JP_ALLOWED = set("\u3000、。！？「」『』…―～・（）‥☆★♪→←↑↓＿＆％＃＋－／：；＜＞＠［］＾｛｝｜￡\r\n")


def load(iso, jsonp):
    files = json.load(open(jsonp, encoding="utf-8"))["files"]
    return files, open(iso, "rb").read()


def en_decode(payload, tokens, depth=0):
    if depth > 12:
        return ""
    out = []
    i = 0
    while i < len(payload):
        b = payload[i]
        if b == 0:
            break
        if 0x10 <= b <= 0x15 and i + 1 < len(payload):
            off = (b - 0x10) * 0x800 + payload[i + 1] * 8
            out.append(en_decode(tokens[off:off + 8].split(b"\0")[0], tokens, depth + 1))
            i += 2
            continue
        if b == 0x0F:
            out.append("{name}")
        elif b in (0x0A, 0x0D):
            out.append("\n")
        elif 0x20 <= b <= 0x7E and b != 0x60:
            out.append(chr(b))
        elif b in GLYPHS:
            out.append(GLYPHS[b])
        else:
            out.append("<%02x>" % b)
        i += 1
    return "".join(out)


def jp_text(payload):
    """Decode a JP A2 payload as text; reject binary/false-positive blocks."""
    try:
        t = payload.decode("cp932")
    except UnicodeDecodeError:
        return None
    if not t or "\x00" in t:
        return None
    if any(ord(c) < 0x20 and c not in "\r\n" for c in t):
        return None
    good = sum(1 for c in t if ("\u3040" <= c <= "\u30ff") or ("\u4e00" <= c <= "\u9fff")
               or c in JP_ALLOWED or 0x20 <= ord(c) < 0x7F or 0xFF01 <= ord(c) <= 0xFF5E)
    if good < 0.85 * len(t):
        return None
    return t.replace("\r\n", "\n").replace("\r", "\n")


def main():
    jf, ji = load(os.path.join(GEN, "..", "original.iso"), os.path.join(GEN, "disc.json"))
    ef, ei = load(os.path.join(GEN, "english", "disc.iso"), os.path.join(GEN, "english", "disc.json"))
    fnt_lba, fnt_size = ef["FONT/FNT."]
    fnt = ei[fnt_lba * 2048:fnt_lba * 2048 + fnt_size]
    tokens = fnt[0x11E0:0x11E0 + 6 * 0x800]
    work = os.path.join(ROOT, "work")
    known = set()
    known_en = {}
    for fn in ("dialogue.jsonl", "script_ui.jsonl"):
        p = os.path.join(work, fn)
        if os.path.exists(p):
            for line in open(p, encoding="utf-8"):
                r = json.loads(line)
                known.add(r["id"])
                raw = bytes.fromhex(r.get("en_raw") or "").rstrip(b"\0")
                known_en.setdefault(r["id"], set()).add(raw.hex())
    recs = {}
    variants = {}
    skipped_short = set()
    rejected = []
    for name, entry in sorted(jf.items()):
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
            mode = a[i + 1]
            if mode > 4:
                i += 1
                continue
            n = WORD(a, i + 4) & 0xFFFF
            if (n < 1 or n > 2048 or i + n + 12 > size or a[i + 10 + n] != 0 or a[i + 11 + n] != 10
                    or b[i:i + 2] != a[i:i + 2] or b[i + 4:i + 6] != a[i + 4:i + 6]):
                i += 1
                continue
            jp = a[i + 10:i + 10 + n]
            en = b[i + 10:i + 10 + n]
            rid = hashlib.sha256(jp).hexdigest()
            if rid in known:
                if mode <= 1 and b"/s" not in jp and n >= 4:
                    en_trim = en.rstrip(b"\0")
                    if en_trim and b"\0" not in en_trim and en_trim.hex() not in known_en[rid]:
                        vr = variants.get(rid)
                        if vr is None:
                            vr = variants[rid] = {"id": rid, "block_size": n, "en_variants": []}
                        v = next((x for x in vr["en_variants"] if x["en_raw"] == en_trim.hex()), None)
                        if v is None:
                            v = {"en_raw": en_trim.hex(), "locs": []}
                            vr["en_variants"].append(v)
                        v["locs"].append(f"{name}@{i:#x}")
                i += 1
                continue
            if mode >= 2 or b"/s" in jp:
                i += 1
                continue
            if n < 4:
                skipped_short.add(rid)
                i += 1
                continue
            t = jp_text(jp)
            if t is None:
                rejected.append((name, hex(i), mode, jp.hex()[:80]))
                i += 1
                continue
            rec = recs.get(rid)
            if rec is None:
                rec = recs[rid] = {
                    "id": rid, "files": [], "mode": mode, "jp": t, "jp_raw": jp.hex(),
                    "en_raw": en.hex(), "en_text": en_decode(en, tokens),
                    "en_has_name": "{name}" in en_decode(en, tokens),
                    "en_variants": [],
                }
            if name not in rec["files"]:
                rec["files"].append(name)
            rec.setdefault("locs", []).append(f"{name}@{i:#x}")
            if en.hex() not in [v["en_raw"] for v in rec["en_variants"]]:
                rec["en_variants"].append({"en_raw": en.hex(), "en_text": en_decode(en, tokens)})
            i += 1
    # Keep only records actually outside the existing index.
    out = os.path.join(work, "dialogue_extra.jsonl")
    with open(out, "w", encoding="utf-8") as f:
        for rid in sorted(recs):
            f.write(json.dumps(recs[rid], ensure_ascii=False) + "\n")
    multi = sum(1 for r in recs.values() if len(r["en_variants"]) > 1)
    print("extra dialogue ids:", len(recs), "locations:", sum(len(r["locs"]) for r in recs.values()))
    print("with multiple EN variants:", multi)
    print("with {name} token:", sum(1 for r in recs.values() if r["en_has_name"]))
    print("skipped single-glyph ids:", len(skipped_short))
    print("rejected JP blocks:", len(rejected))
    for r in rejected[:10]:
        print("  reject", r)
    vout = os.path.join(work, "dialogue_variants.jsonl")
    with open(vout, "w", encoding="utf-8") as f:
        for rid in sorted(variants):
            f.write(json.dumps(variants[rid], ensure_ascii=False) + "\n")
    print("indexed ids with extra EN variants:", len(variants),
          "variant blocks:", sum(len(v["en_variants"]) for v in variants.values()),
          "locations:", sum(len(x["locs"]) for v in variants.values() for x in v["en_variants"]))
    for rid in sorted(variants):
        v = variants[rid]
        print("  variant", rid[:8], "blocksize", v["block_size"],
              [(x["en_raw"][:16], len(x["locs"])) for x in v["en_variants"]])


if __name__ == "__main__":
    main()
