#!/usr/bin/env python3
"""Build translations/pt-BR/ (pt-BR subtitle file + manifest-v2 runtime package)
from work/dialogue.jsonl + work/translations/*.json.

The package validations mirror loadPtPackage()/patchEnglishDialogue() in host.cpp.
"""
import glob, json, os, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, "work")
OUT = os.path.join(ROOT, "translations", "pt-BR")
GEN = os.path.normpath(os.path.join(ROOT, "..", "London-Seirei-Tanteidan-Recompiled",
                                    "build-linux", "private", "generated"))

# Accent glyph code assignment (all printable ASCII that normal dialogue does
# not use, except the 8 parser-special bytes 0x05/0x06/0x16..0x1B which host.cpp
# explicitly supports as accent codes inside patched ranges).
ACCENTS_LOWER = {
    "ã": 0x05, "é": 0x06, "ç": 0x16, "ê": 0x17, "á": 0x18, "í": 0x19, "ó": 0x1A, "ú": 0x1B,
    "à": ord("@"), "â": ord("#"), "ô": ord("$"), "õ": ord("%"), "ü": ord("&"), "ñ": ord("~"),
}
ACCENTS_UPPER = {
    "Á": ord("*"), "À": ord("+"), "Â": ord("="), "Ã": ord("<"), "Ç": ord(">"),
    "É": ord("["), "Ê": ord("]"), "Í": ord("^"), "Ó": ord("_"), "Ô": ord("`"),
    "Õ": ord("{"), "Ú": ord("|"), "Ü": ord("}"),
}
ACCENTS = {**ACCENTS_LOWER, **ACCENTS_UPPER}
ACCENT_BY_CP = {ord(ch): code for ch, code in ACCENTS.items()}
ACCENT_BASE = {ch: ch.lower() if ch not in "Ç" else "c" for ch in ACCENTS}
ACCENT_BASE["Ç"] = "c"
RESERVED_PRINTABLE = {c for c in ACCENTS.values() if c >= 0x20}
MAX_LINE_PX = 280


def load_fnt_en():
    files = json.load(open(os.path.join(GEN, "english", "disc.json")))["files"]
    lba, size = files["FONT/FNT."]
    with open(os.path.join(GEN, "english", "disc.iso"), "rb") as f:
        f.seek(lba * 2048)
        return f.read(size)


def load_records():
    recs = {}
    for line in open(os.path.join(WORK, "dialogue.jsonl"), encoding="utf-8"):
        r = json.loads(line)
        recs[r["id"]] = r
    return recs


def load_translations():
    out = {}
    for path in sorted(glob.glob(os.path.join(WORK, "translations", "*.json"))):
        out.update(json.load(open(path, encoding="utf-8")))
    return out


def normalize(text):
    repl = {"\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"', "\u2014": "-",
            "\u2013": "-", "\u2026": "...", "\u3000": " "}
    for a, b in repl.items():
        text = text.replace(a, b)
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    lines = [ln.strip() for ln in text.split("\n")]
    return "\n".join(lines).strip()


def encode(text):
    """UTF-8 pt-BR -> game byte stream (accent codes). Returns None on failure."""
    out = bytearray()
    i = 0
    while i < len(text):
        ch = text[i]
        cp = ord(ch)
        i += 1
        if cp == 0x2026:
            out += b"..."
            continue
        if cp < 0x80:
            if cp == 0 or cp in RESERVED_PRINTABLE:
                return None, "literal reserved char %r" % ch
            out.append(cp)
            continue
        code = ACCENT_BY_CP.get(cp)
        if code is None:
            return None, "unmapped char %r" % ch
        out.append(code)
    return bytes(out), ""


def text_width(text, widths):
    best = cur = 0
    line = 0
    for ch in text:
        if ch == "\n":
            best = max(best, cur)
            cur = 0
            continue
        cp = ord(ch)
        if cp < 0x80:
            code = cp
            if cp in RESERVED_PRINTABLE:
                return 10 ** 9
        else:
            code = ACCENT_BY_CP.get(cp)
            if code is None:
                return 10 ** 9
            base = ACCENT_BASE.get(ch)
            code = ord(base)
        w = widths[code - 0x20] if code >= 0x20 else 0
        if w == 0 and code < 0x20:
            # control accent codes: width of the base letter
            for bch, bcode in ACCENTS.items():
                if bcode == code:
                    w = widths[ord(ACCENT_BASE[bch]) - 0x20]
                    break
        cur += w
    return max(best, cur)


def make_glyph_rows():
    from PIL import Image, ImageDraw, ImageFont
    font = ImageFont.truetype("/usr/share/fonts/TTF/DejaVuSans.ttf", 11)

    def render(ch):
        img = Image.new("L", (12, 12), 0)
        d = ImageDraw.Draw(img)
        bb = d.textbbox((0, 0), ch, font=font)
        d.text((-bb[0], 10 - bb[3]), ch, font=font, fill=255)
        px = img.load()
        rows = []
        for y in range(12):
            v = 0
            for x in range(12):
                if px[x, y] > 110:
                    v |= 1 << (11 - x)
            rows.append(v)
        return rows

    glyphs = []
    for ch, code in sorted(ACCENTS.items(), key=lambda kv: kv[1]):
        glyphs.append({"codepoint": "U+%04X" % ord(ch), "code": code, "base": ACCENT_BASE[ch],
                       "slot": 0, "rows": render(ch)})
    return glyphs


def build_glyph_pack(widths):
    glyphs = make_glyph_rows()
    # Assign reserved FNT slab slots without duplicating: bands 44..45, 21 per band.
    # Slot s: band = s // 21 must satisfy 384*band in [0x4200, 0x4500) -> bands 44,45.
    slots = []
    for band in (44, 45):
        for k in range(21):
            slots.append(band * 21 + k)
    for i, g in enumerate(glyphs):
        g["slot"] = slots[i]
        g["base_width"] = widths[ord(g["base"]) - 0x20]
    return {"schema": "london-ptbr-glyph-pack-v1", "glyphs": glyphs}


def main():
    fnt = load_fnt_en()
    widths = list(fnt[0x1100:0x11E0])
    assert len(widths) == 224
    recs = load_records()
    trans = load_translations()
    print("records=%d translations=%d" % (len(recs), len(trans)))
    unknown = [k for k in trans if k not in recs]
    if unknown:
        print("WARNING: %d translation keys not in dialogue.jsonl" % len(unknown))

    entries = []
    lines = {}
    stats = {"ok": 0, "no_en": 0, "name": 0, "overflow": 0, "width": 0, "encode": 0}
    for rid, raw in trans.items():
        r = recs.get(rid)
        if not r:
            continue
        pt = normalize(raw)
        if not pt:
            continue
        lines[rid] = pt
        if r["en_has_name"]:
            stats["name"] += 1
            continue
        en = bytes.fromhex(r["en_raw"])
        z = en.find(b"\x00")
        en = en if z < 0 else en[:z]
        block_size = len(bytes.fromhex(r["jp_raw"]))
        if not en:
            stats["no_en"] += 1
            continue
        enc, why = encode(pt)
        if enc is None:
            stats["encode"] += 1
            print("ENCODE FAIL", rid[:8], why, repr(pt[:50]))
            continue
        if len(enc) + 1 > block_size:
            stats["overflow"] += 1
            print("OVERFLOW", rid[:8], "len=%d block=%d" % (len(enc), block_size), repr(pt[:60]))
            continue
        w = text_width(pt, widths)
        if w > MAX_LINE_PX:
            stats["width"] += 1
            print("WIDTH", rid[:8], w, repr(pt[:60]))
            continue
        entries.append({"id": rid, "en_raw_hex": en.hex(), "ptbr": pt, "block_size": block_size})
        stats["ok"] += 1
    print("package entries:", stats)

    os.makedirs(os.path.join(OUT, "codec"), exist_ok=True)
    os.makedirs(os.path.join(OUT, "chapters"), exist_ok=True)
    glyph_doc = build_glyph_pack(widths)
    json.dump(glyph_doc, open(os.path.join(OUT, "codec", "glyphs.json"), "w"), ensure_ascii=False, indent=1)
    json.dump({}, open(os.path.join(OUT, "codec", "ligatures.json"), "w"))
    json.dump({"schema": "london-ptbr-width-table-v1", "ram_address": "0x134f20", "widths": widths},
              open(os.path.join(OUT, "codec", "widths_134f20.json"), "w"))
    chapter = {"schema": "london-ptbr-chapter-v1", "dialogues": entries}
    json.dump(chapter, open(os.path.join(OUT, "chapters", "ch01.json"), "w"), ensure_ascii=False, indent=0)
    manifest = {
        "schema": "london-ptbr-manifest-v2",
        "name": "Português brasileiro",
        "description": "Legendas e diálogos em português do Brasil",
        "version": "0.2",
        "author": "Comunidade",
        "compatible": ["SLPS01787"],
        "dependencies": [],
        "chapters": [{"file": "chapters/ch01.json"}],
        "codec": {"schema": "london-en-codec-v1", "glyphs": "codec/glyphs.json",
                  "ligatures": "codec/ligatures.json", "widths": "codec/widths_134f20.json",
                  "max_line_width_px": MAX_LINE_PX},
    }
    json.dump(manifest, open(os.path.join(OUT, "manifest.json"), "w"), ensure_ascii=False, indent=2)
    json.dump(lines, open(os.path.join(OUT, "lines.json"), "w"), ensure_ascii=False, indent=0, sort_keys=True)
    print("lines.json entries:", len(lines), "glyphs:", len(glyph_doc["glyphs"]),
          "max width seen:", max([text_width(t, widths) for t in lines.values()] or [0]))


if __name__ == "__main__":
    main()
