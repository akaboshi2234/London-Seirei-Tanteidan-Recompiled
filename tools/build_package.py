#!/usr/bin/env python3
"""Build translations/pt-BR/ (pt-BR subtitle file + manifest-v2 runtime package)
from work/dialogue.jsonl + work/translations/*.json.

The package validations mirror loadPtPackage()/patchEnglishDialogue() in host.cpp.
"""
import glob, json, os, re, struct, sys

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
# ASCII base letter for each accented glyph. host.cpp reads base[0] as the
# width-table index (ptBaseWidth), so this must stay plain ASCII: a UTF-8 base
# byte (0xC3) silently indexes the table at 163 and advances every accent by
# 4 px, colliding with the next letter.
ACCENT_BASE = {
    "ã": "a", "é": "e", "ç": "c", "ê": "e", "á": "a", "í": "i",
    "ó": "o", "ú": "u", "à": "a", "â": "a", "ô": "o", "õ": "o",
    "ü": "u", "ñ": "n",
    "Á": "A", "À": "A", "Â": "A", "Ã": "A", "Ç": "C",
    "É": "E", "Ê": "E", "Í": "I", "Ó": "O", "Ô": "O", "Õ": "O",
    "Ú": "U", "Ü": "U",
}
RESERVED_PRINTABLE = {c for c in ACCENTS.values() if c >= 0x20}
MAX_LINE_PX = 280


def load_en_file(name):
    files = json.load(open(os.path.join(GEN, "english", "disc.json")))["files"]
    lba, size = files[name]
    with open(os.path.join(GEN, "english", "disc.iso"), "rb") as f:
        f.seek(lba * 2048)
        return f.read(size)


def load_fnt_en():
    return load_en_file("FONT/FNT.")


def load_records():
    recs = {}
    for line in open(os.path.join(WORK, "dialogue.jsonl"), encoding="utf-8"):
        r = json.loads(line)
        recs[r["id"]] = r
    return recs


def load_translations():
    out = {}
    for path in sorted(glob.glob(os.path.join(WORK, "translations", "*.json"))):
        base = os.path.basename(path)
        if base == "batch_002.json":
            continue  # extra dialogue batch is loaded separately
        if base.startswith("dialogue_fixes"):
            continue  # overlaid on both batches by load_dialogue_fixes()
        out.update(json.load(open(path, encoding="utf-8")))
    return out


def load_dialogue_fixes():
    """Post-review dialogue overrides (id -> text), kept in their own files so
    the running batches are never rewritten. Overlaid on main and extra."""
    out = {}
    for path in sorted(glob.glob(os.path.join(WORK, "translations", "dialogue_fixes*.json"))):
        out.update(json.load(open(path, encoding="utf-8")))
    return out


def load_extra_records():
    path = os.path.join(WORK, "dialogue_extra.jsonl")
    if not os.path.exists(path):
        return []
    return [json.loads(line) for line in open(path, encoding="utf-8") if line.strip()]


def load_extra_translations():
    path = os.path.join(WORK, "translations", "batch_002.json")
    trans = {}
    if os.path.exists(path):
        trans = json.load(open(path, encoding="utf-8"))
    trans.update(load_dialogue_fixes())
    return trans


def load_indexed_variants():
    path = os.path.join(WORK, "dialogue_variants.jsonl")
    if not os.path.exists(path):
        return []
    return [json.loads(line) for line in open(path, encoding="utf-8") if line.strip()]


def append_indexed_variants(entries, lines, widths):
    """Emit static entries for extra English block variants of indexed ids.

    work/dialogue_variants.jsonl lists, for ids already covered by
    dialogue.jsonl / script_ui.jsonl, the different English block bytes found
    at other disc locations of the same JP payload. Reuse the record's primary
    pt-BR text so the same JP line reads the same everywhere. When the variant
    bytes are already handled by another entry (the fan patch reuses one
    English block for two different JP lines), keep that existing text: the
    runtime already replaces the block and cannot tell the locations apart.
    """
    recs = load_indexed_variants()
    if not recs:
        return
    blocks = {}
    primary = {}
    for e in entries:
        if "en_raw_hex" in e:
            blocks.setdefault((e["block_size"], e["en_raw_hex"]), e.get("ptbr", ""))
            primary.setdefault(e["id"], e)
    stats = {"ok": 0, "dupes": 0, "other_text": 0, "missing": 0, "overflow": 0, "width": 0, "encode": 0}
    for r in recs:
        rid = r["id"]
        pe = primary.get(rid)
        if pe is None or not isinstance(pe.get("ptbr"), str):
            stats["missing"] += 1
            print("VARIANT NO PRIMARY", rid[:8])
            continue
        text = pe["ptbr"]
        enc, why = encode(text.replace("{name}", "\x0f"))
        if enc is None:
            stats["encode"] += 1
            print("VARIANT ENCODE FAIL", rid[:8], why, repr(text[:50]))
            continue
        block_size = r["block_size"]
        if block_size != pe["block_size"] or len(enc) + 1 > block_size:
            stats["overflow"] += 1
            print("VARIANT OVERFLOW", rid[:8], "len=%d block=%d" % (len(enc), block_size), repr(text[:60]))
            continue
        if text_width(text, widths) > MAX_LINE_PX:
            stats["width"] += 1
            print("VARIANT WIDTH", rid[:8], text_width(text, widths), repr(text[:60]))
            continue
        for v in r.get("en_variants", []):
            vh = bytes.fromhex(v["en_raw"]).rstrip(b"\0").hex()
            if not vh:
                continue
            key = (block_size, vh)
            old = blocks.get(key)
            if old is not None:
                if old == text:
                    stats["dupes"] += 1
                else:
                    stats["other_text"] += 1
                continue
            blocks[key] = text
            entries.append({"id": rid, "en_raw_hex": vh, "ptbr": text, "block_size": block_size})
            stats["ok"] += 1
    print("indexed variant entries:", stats)


def normalize_extra(text):
    # batch_002 is already line-normalised by the batch validator; keep
    # intentional leading spaces (signature/checklist indents shared with the
    # page entries) instead of stripping every line like normalize().
    repl = {"\u2018": "'", "\u2019": "'", "\u201c": '"', "\u201d": '"',
            "\u2014": "-", "\u2013": "-", "\u2026": "...", "\u3000": " "}
    for a, b in repl.items():
        text = text.replace(a, b)
    return text.replace("\r\n", "\n").replace("\r", "\n").strip()


def append_extra_dialogue(entries, lines, widths):
    """Emit the A2 mode 0/1 records skipped by extract_dialogue.py.

    work/dialogue_extra.jsonl + work/translations/batch_002.json are a separate
    batch so the main dialogue batch indices stay untouched. Each runtime
    variant of every extra record becomes a static entry matching the exact
    English block bytes; records sharing an English block with an existing entry
    must use the same pt-BR text (conflict -> error).
    """
    recs = load_extra_records()
    if not recs:
        return
    trans = load_extra_translations()
    missing = [r["id"] for r in recs if r["id"] not in trans]
    if missing:
        raise ValueError("Extra dialogue translations missing (%d): %s"
                         % (len(missing), missing[0][:8]))
    blocks = {}
    for e in entries:
        if "en_raw_hex" in e:
            blocks[(e["block_size"], e["en_raw_hex"])] = e.get("ptbr", "")
    stats = {"ok": 0, "dupes": 0, "overflow": 0, "width": 0, "encode": 0, "empty_en": 0}
    seen_lines = set()
    for r in recs:
        rid = r["id"]
        raw = trans.get(rid)
        if not isinstance(raw, str):
            continue
        pt = normalize_extra(raw)
        if not pt:
            continue
        if rid not in seen_lines:
            lines[rid] = pt
            seen_lines.add(rid)
        text = pt.replace("{name}", "\x0f")
        en_full = bytes.fromhex(r["en_raw"])
        block_size = len(bytes.fromhex(r["jp_raw"]))
        enc, why = encode(text)
        if enc is None:
            stats["encode"] += 1
            print("EXTRA ENCODE FAIL", rid[:8], why, repr(pt[:50]))
            continue
        if len(enc) + 1 > block_size:
            stats["overflow"] += 1
            print("EXTRA OVERFLOW", rid[:8], "len=%d block=%d" % (len(enc), block_size), repr(pt[:60]))
            continue
        if text_width(text, widths) > MAX_LINE_PX:
            stats["width"] += 1
            print("EXTRA WIDTH", rid[:8], text_width(text, widths), repr(pt[:60]))
            continue
        variants = [v.get("en_raw", "") for v in r.get("en_variants", [])]
        if r.get("en_raw") and r["en_raw"] not in variants:
            variants.insert(0, r["en_raw"])
        if not any(bytes.fromhex(vh).rstrip(b"\0") for vh in variants):
            stats["empty_en"] += 1
            continue
        for vh in variants:
            en = bytes.fromhex(vh).rstrip(b"\0")
            if not en or b"\0" in en:
                continue
            key = (block_size, en.hex())
            old = blocks.get(key)
            if old is not None:
                if old != text:
                    raise ValueError("Conflicting extra English block: %s (existing %r vs %r)"
                                     % (rid[:8], old[:40], text[:40]))
                stats["dupes"] += 1
                continue
            blocks[key] = text
            entries.append({"id": rid, "en_raw_hex": en.hex(), "ptbr": text,
                            "block_size": block_size})
            stats["ok"] += 1
    print("extra package entries:", stats)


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


def decode_ascii_glyphs(fnt):
    """Decode the game's 12-row FNT bitmaps for printable ASCII chars."""
    ctbl = load_en_file("FONT/CODE.TBL")
    slots = {}
    for i in range(0, len(ctbl) - 1, 2):
        code = ctbl[i] | (ctbl[i + 1] << 8)
        slots.setdefault(code, i // 2)
    glyphs = {}
    for code, slot in slots.items():
        if not 0x20 <= code < 0x7F:
            continue
        band, k = divmod(slot, 21)
        boff, shift = (12 * k) // 8, (12 * k) % 8
        rows = []
        for r in range(12):
            off = band * 384 + r * 32 + boff
            v = (fnt[off] << 16) | (fnt[off + 1] << 8) | fnt[off + 2]
            v = ((v << shift) & 0xFFFFFF) >> 12
            rows.append((~v) & 0xFFF)
        glyphs.setdefault(chr(code), rows)
    return glyphs


def _row_bits(cols):
    v = 0
    for c in cols:
        v |= 1 << (11 - c)
    return v


def make_glyph_rows(fnt):
    # Compose each accented glyph from the game's own base letter (so metrics,
    # stroke weight and baseline match unaccented text) plus hand-drawn
    # diacritics in the free rows above it. Lowercase letters occupy rows 3-9,
    # leaving rows 0-1 for the accent and row 2 as a clear separator. Capitals
    # occupy rows 1-9, so one body row is dropped to fit an accent on row 0.
    base = decode_ascii_glyphs(fnt)

    def compose(ch):
        b = ACCENT_BASE[ch]
        rows = base[b][:]
        xs = [x for v in base[b] for x in range(12) if v & (1 << (11 - x))]
        cx = (min(xs) + max(xs)) // 2
        if ch.islower():
            if ch == "ç":
                rows[10], rows[11] = _row_bits([1, 2]), _row_bits([1])
            elif ch == "í":
                rows[0], rows[1] = _row_bits([1]), _row_bits([0])
            elif ch in "ãõñ":
                rows[0], rows[1] = _row_bits([1, 2, 4]), _row_bits([0, 2, 3])
            elif ch in "áéóú":
                rows[0], rows[1] = _row_bits([2, 3]), _row_bits([1])
            elif ch == "à":
                rows[0], rows[1] = _row_bits([0, 1]), _row_bits([2])
            elif ch in "âêô":
                rows[0], rows[1] = _row_bits([2]), _row_bits([1, 3])
            elif ch == "ü":
                rows[1] = _row_bits([1, 3])
            else:
                raise ValueError("No accent shape for " + ch)
            return rows
        if ch == "Ç":
            rows[10], rows[11] = _row_bits([1, 2]), _row_bits([1])
            return rows
        drop = {"A": 2, "C": 5, "E": 7, "I": 5, "O": 5, "U": 5}[b]
        body = [base[b][i] for i in range(1, 10) if i != drop]
        rows = [0] * 12
        for i, v in enumerate(body):
            rows[2 + i] = v
        if ch in "ÁÉÍÓÚ":
            rows[0] = _row_bits([cx, cx + 1])
        elif ch == "À":
            rows[0] = _row_bits([cx - 1, cx])
        elif ch in "ÂÊÔ":
            rows[0] = _row_bits([cx - 1, cx, cx + 1])
        elif ch in "ÃÕ":
            rows[0] = _row_bits([cx - 1, cx, cx + 2])
        elif ch == "Ü":
            rows[0] = _row_bits([cx - 1, cx + 1])
        else:
            raise ValueError("No accent shape for " + ch)
        return rows

    glyphs = []
    for ch, code in sorted(ACCENTS.items(), key=lambda kv: kv[1]):
        glyphs.append({"codepoint": "U+%04X" % ord(ch), "code": code,
                       "base": ACCENT_BASE[ch], "slot": 0, "rows": compose(ch)})
    return glyphs


def build_glyph_pack(widths, fnt):
    glyphs = make_glyph_rows(fnt)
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


def load_menu_exes():
    jf = json.load(open(os.path.join(GEN, "disc.json")))["files"]
    ef = json.load(open(os.path.join(GEN, "english", "disc.json")))["files"]

    def load(files, path):
        lba, size = files["SEIRE.EXE"]
        with open(path, "rb") as f:
            f.seek(lba * 2048)
            return f.read(size)

    return (load(jf, os.path.join(GEN, "..", "original.iso")),
            load(ef, os.path.join(GEN, "english", "disc.iso")))


# A few EXE tables place a pointer list directly before the text; the text
# starts after it. Offsets are relative to the file offset key in the source.
MENU_TEXT_START = {0x8234c: 64}


def next_nonzero(data, pos):
    while pos < len(data) and data[pos] == 0:
        pos += 1
    return pos


def build_menus(widths):
    import hashlib
    src_path = os.path.join(ROOT, "tools", "menus.pt-BR.json")
    if not os.path.exists(src_path):
        return {"schema": "london-ptbr-menu-v1", "entries": []}
    src = json.load(open(src_path, encoding="utf-8"))
    jp, en = load_menu_exes()
    entries = []
    for key, text in src.items():
        if key.startswith("_") or not text:
            continue
        if not key.startswith("exe@"):
            raise ValueError("Bad menu key " + key)
        off = int(key[4:], 16)
        start = off + MENU_TEXT_START.get(off, 0)
        z = en.find(b"\x00", start)
        if z < 0:
            raise ValueError("Unterminated menu string " + key)
        en_raw = en[start:z]
        if not en_raw:
            raise ValueError("Empty English menu string " + key)
        zj = jp.find(b"\x00", start)
        if zj < 0:
            raise ValueError("Unterminated Japanese string " + key)
        slot = next_nonzero(jp, zj + 1) - start
        if slot <= len(en_raw):
            raise ValueError("Menu slot smaller than English text: " + key)
        prefix = b""
        for line in en_raw.split(b"\r"):
            if line.startswith(b"\x0c"):
                prefix = re.match(rb"\x0c[\x08\x09 ]*", line).group(0)
                break
        out = bytearray()
        accented = False
        i = 0
        while i < len(text):
            if text.startswith("{s}", i):
                out += prefix
                i += 3
                continue
            if text.startswith("{d}", i):
                out.append(0x0E)
                i += 3
                continue
            if text.startswith("{x", i):
                j = text.find("}", i)
                out.append(int(text[i + 2:j], 16))
                i = j + 1
                continue
            if text[i] == "{":
                raise ValueError("Unknown placeholder in " + key)
            ch = text[i]
            i += 1
            if ch == "\r":
                out.append(0x0D)
                continue
            if ch == "\n":
                out.append(0x0A)
                continue
            cp = ord(ch)
            if cp == 0x2026:
                out += b"..."
                continue
            if cp < 0x20:
                out.append(cp)
                continue
            if cp < 0x80:
                if cp in RESERVED_PRINTABLE:
                    raise ValueError("Reserved layout char %r in menu %s; use {x%02x}" % (ch, key, cp))
                out.append(cp)
                continue
            code = ACCENT_BY_CP.get(cp)
            if code is None:
                raise ValueError("Unmapped char %r in menu %s" % (ch, key))
            out.append(code)
            accented = True
        data = bytes(out)
        if len(data) + 1 > slot:
            raise ValueError("Menu %s overflows slot: %d+1 > %d (%r)" % (key, len(data), slot, text))
        if b"\x00" in data:
            raise ValueError("NUL in menu text " + key)
        plain = text.replace("{s}", "").replace("{d}", "0")
        plain = re.sub(r"\{x[0-9a-fA-F]{2}\}", "", plain)
        for line in plain.replace("\r", "\n").split("\n"):
            vis = "".join(c for c in line if ord(c) >= 0x20)
            if not vis:
                continue
            w = text_width(vis, widths)
            if w > MAX_LINE_PX:
                raise ValueError("Menu %s line too wide (%d px): %r" % (key, w, line))
        entries.append({
            "id": hashlib.sha256(en_raw).hexdigest()[:16],
            "off": start,
            "en_raw_hex": en_raw.hex(),
            "pt_raw_hex": data.hex(),
            "ptbr": plain.replace("\r", "\n"),
            "slot": slot,
            "range": accented,
        })
    if len(entries) != len([k for k, v in src.items() if not k.startswith("_") and v]):
        raise ValueError("Menu entries lost")
    print("menus:", len(entries), "strings,", sum(1 for e in entries if e["range"]), "accent ranges")
    return {"schema": "london-ptbr-menu-v1", "entries": entries}


def append_script_ui(entries, lines, widths):
    with open(os.path.join(ROOT, 'tools', 'script_ui.pt-BR.json'), encoding='utf-8') as f:
        translations = json.load(f)
    seen = {}
    with open(os.path.join(WORK, 'script_ui.jsonl'), encoding='utf-8') as f:
        for rec in map(json.loads, f):
            rid = rec['id']
            if rid not in translations:
                continue
            pt = normalize(translations[rid])
            en = bytes.fromhex(rec['en_raw']).rstrip(b'\0')
            size = len(bytes.fromhex(rec['jp_raw']))
            # A byte after a Cabal dictionary lead is data, not a control.
            tokens = re.sub(rb'[\x10-\x15].', b'?', en, flags=re.S)
            prefixes = re.findall(rb'(?m)^\x0c[\x08 ]+', tokens)
            parts = pt.split('\n')
            if len(prefixes) != rec['jp'].count('/s') or len(parts) < len(prefixes):
                raise ValueError('Unexpected choice layout: ' + rid)
            for i, prefix in enumerate(prefixes, -len(prefixes)):
                parts[i] = prefix.decode('ascii') + parts[i]
            text = '\n'.join(parts)
            if tokens.count(b'\x0f') != text.count('{name}') or text.count('{name}') > 1:
                raise ValueError('Player name mismatch: ' + rid)
            enc, why = encode(text.replace('{name}', '\x0f'))
            if not enc or len(enc) >= size or text_width(text.replace('{name}', 'WWWWWWWW'), widths) > MAX_LINE_PX:
                raise ValueError(f'Invalid script UI {rid}: {why} {pt!r}')
            lines[rid] = pt.replace('{name}', 'o menino')
            if (size, en) in seen:
                if seen[size, en] != text:
                    raise ValueError('Conflicting English block: ' + rid)
                continue
            seen[size, en] = text
            entry = dict(id=rid, block_size=size, ptbr=text, context=rec['files'][0])
            if '{name}' in text:
                entry.update(status='dynamic_name', en_raw_template_hex=en.hex(),
                             en_template='', fallback_pt=lines[rid])
            else:
                entry['en_raw_hex'] = en.hex()
            entries.append(entry)
    if translations.keys() - lines.keys():
        raise ValueError('Script UI missing from extraction')
    print('script UI:', len(translations), 'translations,', len(seen), 'runtime blocks')


def main():
    fnt = load_fnt_en()
    widths = list(fnt[0x1100:0x11E0])
    assert len(widths) == 224
    recs = load_records()
    trans = load_translations()
    fixes = load_dialogue_fixes()
    trans.update({k: v for k, v in fixes.items() if k in recs})
    # Map labels use ordinary A2 records. Keep reviewed labels independent of
    # the autonomous dialogue batches and never change their ordering on disk.
    with open(os.path.join(ROOT, 'tools', 'locations.pt-BR.json'), encoding='utf-8') as f:
        places = json.load(f)
    for rid, label in places.items():
        r = recs[rid]
        data, why = encode(label)
        if not data or len(data) >= len(bytes.fromhex(r['jp_raw'])) or r['en_has_name'] or text_width(label, widths) > MAX_LINE_PX:
            raise ValueError('Invalid location label: ' + rid + ' ' + str(why))
    trans.update(places)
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
            # The reviewed dialogue batches translate these lines as fixed text
            # (vocatives like "garoto" instead of the 0x0F player-name token).
            # Emit them as static entries: the raw English template (including
            # the 0x0F byte) is matched in RAM and replaced by the fixed pt-BR
            # text, so no English line stays on screen. Entries whose pt text
            # still carries {name} keep the token and use the static placeholder
            # path below (no current batch needs it).
            stats["name"] += 1
            pt = pt.replace("{name}", "\x0f")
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
    append_script_ui(entries, lines, widths)
    pages_doc, page_static, page_lines = {"files": []}, [], {}
    if os.path.exists(os.path.join(ROOT, "tools", "pages.pt-BR.json")):
        import build_pages
        pages_doc, page_static, page_lines = build_pages.build(widths)
    entries.extend(page_static)
    lines.update(page_lines)
    append_extra_dialogue(entries, lines, widths)
    append_indexed_variants(entries, lines, widths)

    os.makedirs(os.path.join(OUT, "codec"), exist_ok=True)
    os.makedirs(os.path.join(OUT, "chapters"), exist_ok=True)
    glyph_doc = build_glyph_pack(widths, fnt)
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
    menus = build_menus(widths)
    if menus["entries"]:
        manifest["menus"] = "menus.json"
        json.dump(menus, open(os.path.join(OUT, "menus.json"), "w"), ensure_ascii=False, indent=0)
    import build_items
    items = build_items.build(widths)
    if items["entries"]:
        manifest["items"] = "items.json"
        json.dump(items, open(os.path.join(OUT, "items.json"), "w"), ensure_ascii=False, separators=(",", ":"))
        print("items:", len(items["entries"]), "slot patches")
    import build_skills
    skills = build_skills.build(widths)
    if skills["entries"]:
        manifest["skills"] = "skills.json"
        json.dump(skills, open(os.path.join(OUT, "skills.json"), "w"), ensure_ascii=False, separators=(",", ":"))
        print("skills:", len(skills["entries"]), "slot patches")
    if pages_doc["files"]:
        manifest["pages"] = "pages.json"
        json.dump(pages_doc, open(os.path.join(OUT, "pages.json"), "w"), ensure_ascii=False, separators=(",", ":"))
    json.dump(manifest, open(os.path.join(OUT, "manifest.json"), "w"), ensure_ascii=False, indent=2)
    json.dump(lines, open(os.path.join(OUT, "lines.json"), "w"), ensure_ascii=False, indent=0, sort_keys=True)
    print("lines.json entries:", len(lines), "glyphs:", len(glyph_doc["glyphs"]),
          "max width seen:", max([text_width(t, widths) for t in lines.values()] or [0]))


if __name__ == "__main__":
    main()
