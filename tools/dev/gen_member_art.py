#!/usr/bin/env python3
# Regenerates src/launcher/member-art.inc from a prepared runtime's disc index
# and image. Dev-machine only: needs the Japanese SLPS-01787 disc that the
# launcher's prepare step extracts. The committed header is the fallback the
# launcher ships with; campaignTexture() in host.cpp re-extracts the same
# pixels from the player's own disc once the runtime exists.
# Usage: gen_member_art.py <disc.json> <original.iso> <output-file>
import json, struct, sys

disc_path, iso_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
disc = json.load(open(disc_path))['files']
iso = open(iso_path, 'rb')

def read_file(name):
    sector, size = disc[name]
    iso.seek(sector * 2048)
    return iso.read(size)

def parse(data):
    off = 8
    clen, cx, cy, cw, ch = struct.unpack_from('<IHHHH', data, off)
    clut = data[off + 12:off + clen]
    off += clen
    ilen, ix, iy, iw, ih = struct.unpack_from('<IHHHH', data, off)
    return dict(clut=clut, w=iw * 4, h=ih, pix=data[off + 12:off + ilen])

# Tile rectangles and CLUT rows exactly as campaignTexture() draws them: body
# first, then the head piece over it. The protagonist (member0) carries the
# palette the game itself uses on the field: body row 0, head row 2.
specs = {
    0: ('SHJ', [(28, 18, 25, 33, 7, 30, 0), (20, 54, 21, 22, 7, 13, 2)]),
    1: ('HRN', [(0, 24, 32, 34, 1, 28, 0), (0, 0, 25, 22, 6, 11, 1)]),
    2: ('AIB', [(0, 0, 24, 38, 8, 24, 1)]),
    3: ('SRT', [(0, 42, 35, 44, 1, 18, 2), (0, 0, 21, 20, 9, 1, 2)]),
}

out = {}
for cid, (name, pieces) in specs.items():
    t = parse(read_file(f'PTY/T/{name}.TIM'))
    def clut(ci):
        return t['clut'][ci * 2] | (t['clut'][ci * 2 + 1] << 8)
    colors = []
    def intern(w):
        if w in colors:
            return colors.index(w) + 1
        colors.append(w)
        return len(colors)
    canvas = [[0] * 40 for _ in range(64)]
    for (x, y, w, h, dx, dy, row) in pieces:
        for j in range(h):
            for i in range(w):
                k = (y + j) * t['w'] + (x + i)
                idx = (t['pix'][k >> 1] >> (4 * (k & 1))) & 15
                if idx == 0:
                    continue
                canvas[dy + j][dx + i] = intern(clut(row * 16 + idx))
    out[cid] = (canvas, colors)

lines = []
lines.append('// Composited 40x64 party sprites for the launcher dial: 8-bit palette')
lines.append('// indices per pixel (0 = transparent) into per-character RGB555 color')
lines.append('// words. Generated from PTY/T/{SHJ,HRN,AIB,SRT}.TIM of the Japanese')
lines.append('// disc by tools/dev/gen_member_art.py. Shipped so the dial can show the')
lines.append("// protagonist before the player's disc is prepared; campaignTexture()")
lines.append('// in host.cpp re-extracts the same pixels from the disc when it exists.')
for cid, (name, pieces) in specs.items():
    desc = ', '.join(f'({x},{y},{w},{h}) row {r}' for x, y, w, h, dx, dy, r in pieces)
    lines.append(f'// member{cid}: PTY/T/{name}.TIM {desc}')
lines.append('')
for cid in range(4):
    canvas, colors = out[cid]
    flat = bytes(v for row in canvas for v in row)
    hexs = flat.hex()
    lines.append(f'static constexpr char memberHex{cid}[]=')
    for i in range(0, len(hexs), 96):
        lines.append(f'    "{hexs[i:i + 96]}"')
    lines.append(';')
    lines.append(f'static constexpr unsigned short memberColor{cid}[{len(colors)}]={{')
    for i in range(0, len(colors), 12):
        tail = ',' if i + 12 < len(colors) else ''
        lines.append('    ' + ','.join('0x%04x' % c for c in colors[i:i + 12]) + tail)
    lines.append('};')
    lines.append(f'static constexpr int memberColorCount{cid}={len(colors)};')
lines.append('')
open(out_path, 'w').write('\n'.join(lines))
print('wrote', out_path, 'colors per member:', [len(out[c][1]) for c in range(4)])
