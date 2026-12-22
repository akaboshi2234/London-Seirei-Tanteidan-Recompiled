#!/usr/bin/env python3
"""Build the battle skills and monsters DAT variant (schema london-ptbr-item-v1).

Source: tools/skills.pt-BR.json keyed by sha256 of the original Japanese field
bytes (cp932, NUL-trimmed).  The builder walks the original and English
BTL/D/*.DAT tables for the skill lists (W_*.DAT) and monster names (MONS.DAT),
checks every slot against the field width (20-byte name, 64-byte help) and the
game's own width table, and emits exact per-slot patches that host.cpp applies
to the English RAM image.
"""
import hashlib, json
from pathlib import Path
from build_package import encode, text_width, GEN

ROOT = Path(__file__).resolve().parents[1]
TABLES = [
    ("BTL/D/MONS.DAT", 84, ("name",)),
    ("BTL/D/W_AIB.DAT", 210, ("name", "help")),
    ("BTL/D/W_HRN.DAT", 210, ("name", "help")),
    ("BTL/D/W_MONS.DAT", 210, ("name", "help")),
    ("BTL/D/W_SHJ.DAT", 210, ("name", "help")),
    ("BTL/D/W_SRT.DAT", 210, ("name", "help")),
]
NAME_WIDTH = 20
HELP_WIDTH = 64
# English fan patch maxima: name 99 px, help line 229 px.
NAME_MAX_PX = 100
HELP_MAX_PX = 229


def _load(name, en):
    folder = Path(GEN) / ("english" if en else "")
    iso = (folder / "disc.iso") if en else (Path(GEN).parent / "original.iso")
    files = json.load(open(folder / "disc.json", encoding="utf-8"))["files"]
    lba, size = files[name]
    with open(iso, "rb") as f:
        f.seek(lba * 2048)
        return f.read(size)


def build(widths):
    src = json.load(open(ROOT / "tools" / "skills.pt-BR.json", encoding="utf-8"))
    if not isinstance(src, dict):
        raise ValueError("skills.pt-BR.json must be an object")
    entries, used = [], set()
    for name, stride, fields in TABLES:
        jp = _load(name, False)
        en = _load(name, True)
        if len(jp) != len(en) or len(jp) % stride:
            raise ValueError("DAT size mismatch: " + name)
        for idx in range(1, len(jp) // stride):
            base = idx * stride
            for fld in fields:
                start = base + (0 if fld == "name" else 20)
                width = NAME_WIDTH if fld == "name" else HELP_WIDTH
                jp_raw = jp[start:start + width].split(b"\0")[0]
                if not jp_raw.strip():
                    continue
                en_raw = en[start:start + width].split(b"\0")[0]
                if not en_raw:
                    raise ValueError("Empty English field: %s #%d %s" % (name, idx, fld))
                sha = hashlib.sha256(jp_raw).hexdigest()
                if sha not in src:
                    raise ValueError("Missing translation for %s #%d %s: %r" %
                                     (name, idx, fld, jp_raw.decode("cp932", "replace")))
                pt = src[sha]
                used.add(sha)
                if "\r" in pt:
                    raise ValueError("Use \\n in skills source: " + sha)
                if "\n" in pt and fld == "name":
                    raise ValueError("Line break in name: " + sha)
                lines = pt.split("\n")
                if fld == "help" and len(lines) > 2:
                    raise ValueError("More than 2 help lines: " + sha)
                limit = NAME_MAX_PX if fld == "name" else HELP_MAX_PX
                for line in lines:
                    if text_width(line, widths) > limit:
                        raise ValueError("Field too wide (%d px): %s %r" %
                                         (text_width(line, widths), sha, pt))
                enc, why = encode(pt.replace("\n", "\r"))
                if not enc:
                    raise ValueError("Invalid characters (%s): %s" % (why, sha))
                if len(enc) >= width:
                    raise ValueError("Field overflow (%d >= %d): %s" % (len(enc), width, sha))
                if b"\x00" in enc:
                    raise ValueError("NUL in translation: " + sha)
                entries.append({
                    "file": name,
                    "off": start,
                    "width": width,
                    "en_raw_hex": en_raw.hex(),
                    "pt_raw_hex": enc.hex(),
                })
    unused = set(src) - used
    if unused:
        raise ValueError("Unused skills translations: %d (e.g. %s)" %
                         (len(unused), sorted(unused)[0]))
    return {"schema": "london-ptbr-item-v1", "entries": entries}
