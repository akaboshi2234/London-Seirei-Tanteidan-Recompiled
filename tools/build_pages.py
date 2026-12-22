#!/usr/bin/env python3
"""Build the M/ page archive variant (schema london-ptbr-page-v1) and the CB
document / CE prompt static script blocks.

Sources:
  tools/pages.pt-BR.json   keyed by the private inventory id ``page:<sha256>``
                           (M/ newspaper/case/item/notice/dossier/destination
                           records and CB documents; the Japanese text is
                           shared, so an id can appear in both).
  tools/prompts.pt-BR.json keyed by ``ce:<sha256>`` (reward/retry prompts).

M/ records are rebuilt with explicit line breaks (the game copies them to a
window and the renderer has no word wrap).  The whole rebuilt file replaces
the English archive on disc reads (host.cpp ptOverlayPageRead); the page
handlers load the file to their own buffer and scan for ``:NN`` records.
"""
import hashlib, json, re
from pathlib import Path
from build_package import encode, text_width, GEN, ROOT

PAGE_FILES = ["M/FG.", "M/KL.", "M/MW.", "M/NP.", "M/SS.", "M/SW."]
MAX_PAGE_PX = 240        # body window inner width used by the fan patch
MAX_TITLE_PX = 240
MAX_NAME_LINE_PX = 236   # lines carrying {name} must still fit with 8 chars
MAX_PAGE_FILE = 18400    # work buffer for the archive is 18432 bytes
FORBIDDEN = (0x3a, 0x2a, 0x3d)  # ':' starts a record, '*' ends the file scan, '=' ends the body


def sha(raw):
    return hashlib.sha256(raw).hexdigest()


def _load(name, en):
    folder = Path(GEN) / ("english" if en else "")
    iso = (folder / "disc.iso") if en else (Path(GEN).parent / "original.iso")
    files = json.load(open(folder / "disc.json", encoding="utf-8"))["files"]
    lba, size = files[name]
    with open(iso, "rb") as f:
        f.seek(lba * 2048)
        return f.read(size)


def parse_records(data):
    recs = []
    ms = list(re.finditer(rb"(?m)^:(\d+)\r?\n", data))
    for k, m in enumerate(ms):
        start, cs = m.start(), m.end()
        if k + 1 < len(ms):
            end = ms[k + 1].start()
        else:
            eof = re.search(rb"(?m)^\*+", data[cs:])
            end = cs + eof.start() if eof else len(data)
        recs.append(dict(num=int(m.group(1)), start=start, cs=cs, end=end))
    return recs


def m_records(jp, en):
    """Pair every JP M/ record with its EN record. Returns dicts with the
    inventory id, the EN text bytes (zeros/CRLF trimmed, up to '=') and the
    original record slot."""
    jm = list(re.finditer(rb"(?ms)^:(\d+)\r?\n(.*?)^={4,}", jp))
    er = parse_records(en)
    if len(jm) != len(er):
        raise ValueError("M/ record count mismatch: %d/%d" % (len(jm), len(er)))
    out = []
    for k, m in enumerate(jm):
        num = int(m.group(1))
        r = er[k]
        if r["num"] != num:
            raise ValueError("M/ record number mismatch: %d/%d" % (num, r["num"]))
        eb = en[r["cs"]:r["end"]]
        sep = eb.find(b"=")
        en_txt = (eb[:sep] if sep >= 0 else eb).rstrip(b"\x00\r\n")
        out.append(dict(num=num, id="page:" + sha(m.group(2).rstrip()),
                        jp_raw=m.group(2), en_raw=en_txt,
                        slot=r["end"] - r["cs"], start=r["start"], cs=r["cs"], end=r["end"]))
    return out


def scan_blocks(name, jp, en):
    """CB document blocks (size at +6) and CE prompt blocks (size at +4)."""
    for m in re.finditer(rb"\xcb\x00|\xce[\x00-\x04]", jp):
        i = m.start()
        document = jp[i] == 0xCB
        size = int.from_bytes(jp[i + (6 if document else 4):i + (8 if document else 6)], "little")
        j = i + 10 + size
        raw = jp[i + 10:j]
        if not size or b"\0" in raw or jp[j:j + 2] != b"\0\n":
            continue
        en_raw = en[i + 10:j].rstrip(b"\0")
        key = ("page:" + sha(raw.rstrip())) if document else ("ce:" + sha(raw))
        yield dict(kind="doc" if document else "ce", file=name, off=i, id=key,
                   size=size, en_raw=en_raw, jp_raw=raw,
                   opcode=0xCB if document else 0xCE, size_off=6 if document else 4)


def _encode_chars(line, prompt=False, page=False):
    enc_line = bytearray()
    i = 0
    while i < len(line):
        if line.startswith("{name}", i):
            if prompt:
                raise ValueError("{name} not allowed here")
            enc_line.append(0x0F)
            i += 6
            continue
        if line.startswith("{d}", i):
            if not prompt:
                raise ValueError("{d} only in prompts")
            enc_line.append(0x0E)
            i += 3
            continue
        if line.startswith("{s}", i):
            enc_line += b"\x0c\x08\x08"
            i += 3
            continue
        if line.startswith("{p}", i):
            # Literal '$' page separator (multi-page notice records).
            if prompt:
                raise ValueError("{p} only in pages")
            enc_line.append(0x24)
            i += 3
            continue
        ch = line[i]
        i += 1
        b, why = encode(ch)
        if b is None:
            raise ValueError("%s in %r" % (why, line))
        enc_line += b
    for b in enc_line:
        if page and b in FORBIDDEN:
            raise ValueError("forbidden page byte %02x in %r" % (b, line))
        if b == 0:
            raise ValueError("NUL in text")
    return bytes(enc_line)


def _encode_lines(text, name_ok=True, prompt=False):
    """Encode source pt text for script blocks (CB/CE). The English fan
    patch separates lines with a single LF (0x0a) and has no trailing break;
    CRLF double-spaces the document/prompt window."""
    out = bytearray()
    lines = text.split("\n")
    for idx, line in enumerate(lines):
        if "{s}" in line:
            if not prompt or not line.startswith("{s}"):
                raise ValueError("unexpected {s} in %r" % line)
        out += _encode_chars(line, prompt)
        if idx < len(lines) - 1:
            out.append(0x0A)
    return bytes(out)


# M/ archive layout controls copied from the English fan patch records:
# the first line ends CRLF then body lines end LF (newspaper/case/dossier);
# item records separate name/value/id with CR 07 and keep LF inside the
# description; notices use LF lines and a trailing 07; destinations are a
# single line.
def _encode_page(name, text):
    lines = text.split("\n")
    out = bytearray()
    last = len(lines) - 1
    for idx, line in enumerate(lines):
        out += _encode_chars(line, page=True)
        if name in ("M/NP.", "M/SS.", "M/KL."):
            if idx == 0:
                out += b"\r\n"
            elif idx < last:
                out += b"\n"
        elif name == "M/FG.":
            if idx <= 2 or idx == last:
                out += b"\r\x07"
            else:
                out += b"\n"
        elif name == "M/MW.":
            if idx < last:
                out += b"\n"
        elif name == "M/SW.":
            if idx < last:
                out += b"\n"
    return bytes(out)


def _width_check(text, widths, limit, where):
    rows = (text.replace("{name}", "WWWWWWWW").replace("{p}", "xx")
                .replace("{d}", "99999").replace("{s}", "").split("\n"))
    for row in rows:
        w = text_width(row, widths)
        if w > limit:
            raise ValueError("%s line too wide (%d px, max %d): %r" % (where, w, limit, row))


def build(widths):
    """Return (pages_doc, static_entries, lines_map)."""
    src = json.load(open(Path(ROOT) / "tools" / "pages.pt-BR.json", encoding="utf-8"))
    prompts_path = Path(ROOT) / "tools" / "prompts.pt-BR.json"
    # CB documents and CE prompts belong to their own translation task; only
    # emit those static blocks once their source file exists.
    prompts = json.load(open(prompts_path, encoding="utf-8")) if prompts_path.exists() else None
    files_doc, entries, lines = [], [], {}
    used = set()
    for name in PAGE_FILES:
        jp, en = _load(name, False), _load(name, True)
        recs = m_records(jp, en)
        out = bytearray(jp[:recs[0]["start"]])
        for r in recs:
            key = r["id"]
            if key not in src:
                raise ValueError("missing page translation: %s (%s #%d)" % (key, name, r["num"]))
            used.add(key)
            text = src[key].rstrip("\n")
            _width_check(text, widths, MAX_PAGE_PX, key)
            body = _encode_page(name, text)
            if len(body) + 5 + 4 > 18432:
                raise ValueError("record too large: " + key)
            out += b":%02d\r\n" % r["num"] + body + (b"\r\n==\r\n" if name == "M/SW." else b"==\r\n")
            entries.append(dict(id=key, file=name, num=r["num"], block_size=r["slot"],
                                en_raw_hex=r["en_raw"].hex(), pt_raw_hex=body.hex(),
                                ptbr=text))
            lines[key] = text.replace("{name}", "o menino").replace("{p}", "$")
        tail = en[recs[-1]["end"]:]
        eof = re.search(rb"(?m)^\*+.*$", tail)
        out += eof.group(0) if eof else tail
        if len(out) > MAX_PAGE_FILE:
            raise ValueError("%s rebuilt too large: %d" % (name, len(out)))
        files_doc.append(dict(name=name, size=len(out), data_hex=bytes(out).hex()))
        print("pages %s: %d records, %d bytes (source %d)" % (name, len(recs), len(out), len(en)))
    extra = src.keys() - used
    # CB documents share the page id space; ids only present in scripts are ok.
    page_ids = {e["id"] for e in entries}

    # CB documents and CE prompts that live inside S/ scripts.
    if prompts is not None:
        seen = {}
        for fname in sorted(k for k in json.load(open(Path(GEN) / "english" / "disc.json"))["files"]
                            if k.startswith("S/")):
            jp, en = _load(fname, False), _load(fname, True)
            for blk in scan_blocks(fname, jp, en):
                key = blk["id"]
                source = prompts if blk["kind"] == "ce" else src
                if key not in source:
                    if blk["kind"] == "doc" and key in page_ids:
                        raise ValueError("CB document id collides with page id: " + key)
                    raise ValueError("missing %s translation: %s (%s @%#x)" %
                                     (blk["kind"], key, fname, blk["off"]))
                text = source[key].rstrip("\n")
                if blk["kind"] == "ce":
                    _width_check(text.replace("{s}", ""), widths, MAX_PAGE_PX, key)
                else:
                    _width_check(text, widths, MAX_PAGE_PX, key)
                body = _encode_lines(text, prompt=blk["kind"] == "ce")
                if len(body) + 1 > blk["size"]:
                    raise ValueError("%s overflows block: %d+1 > %d %r" %
                                     (key, len(body), blk["size"], text[:40]))
                if b"\x00" in body:
                    raise ValueError("NUL in " + key)
                lines[key] = (text.replace("{name}", "o menino").replace("{d}", "0")
                                  .replace("{s}", ""))
                sig = (blk["size"], blk["en_raw"])
                if sig in seen:
                    if seen[sig] != text:
                        raise ValueError("conflicting English block: " + key)
                    continue
                seen[sig] = text
                # Runtime static entries carry game control bytes (no placeholders).
                ptbr_game = (text.replace("{s}", "\x0c\x08\x08")
                                 .replace("{name}", "\x0f").replace("{d}", "\x0e"))
                entries.append(dict(id=key, file=fname, num=0, block_size=blk["size"],
                                    en_raw_hex=blk["en_raw"].hex(), pt_raw_hex=body.hex(),
                                    ptbr=ptbr_game, context="%s %s" % (fname, blk["kind"]),
                                    opcode=blk["opcode"], size_off=blk["size_off"]))
    static = [e for e in entries if e.get("opcode")]
    page_entries = [e for e in entries if not e.get("opcode")]
    pages_doc = dict(schema="london-ptbr-page-v1", files=files_doc, entries=page_entries)
    print("pages: %d entries (%d files), scripts: %d blocks" %
          (len(page_entries), len(files_doc), len(static)))
    return pages_doc, static, lines
