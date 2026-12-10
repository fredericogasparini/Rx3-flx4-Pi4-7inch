#!/usr/bin/env python3
"""The RMX's artwork, made at build time (build-rootfs.sh): nothing of it is stored in the repository.

  make-assets.py IMAGEDATA.DAT OUTDIR

  tab-status.rgb565, tab-rmx.rgb565   the firmware's own STATUS / BEAT FX tab strip (180x50 RGB565, read from the
                                      player's imagedata.dat) with BEAT FX relettered RMX, as STATUS selected and as
                                      RMX selected
  glyphs.rgb565                       the row's lettering: Liberation Sans at the firmware's caption size, one image per
                                      character, on two grounds (light ink on black, dark ink on light grey)

Needs python3-pil and fonts-liberation.
"""
import struct
import sys
from PIL import Image, ImageDraw, ImageFont

FONT = '/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf'
W, H = 180, 50


def rgb565(r, g, b):
    return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3


def save_tab(image, path):
    px = image.load()
    with open(path, 'wb') as out:
        out.write(b''.join(struct.pack('<H', rgb565(*px[x, y])) for y in range(H) for x in range(W)))


def native_tab(data, record):
    """A 180x50 image of imagedata.dat: its record (size at +4, format at +0x18, pixel offset at +0x20)."""
    assert struct.unpack_from('<HH', data, record + 4) == (W, H) and data[record + 0x18] == 2, 'unexpected imagedata.dat'
    offset = struct.unpack_from('<I', data, record + 0x20)[0]
    image = Image.new('RGB', (W, H))
    px = image.load()
    for y in range(H):
        for x in range(W):
            v = struct.unpack_from('<H', data, offset + (y * W + x) * 2)[0]
            px[x, y] = ((v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3)
    return image


def reletter(image):
    """BEAT FX becomes RMX: the label's box is cleared to its ground and RMX drawn at the same capital height and ink."""
    px = image.load()
    ground = px[100, 8]
    differs = lambda c: sum(abs(a - b) for a, b in zip(c, ground)) > 60
    ink_at = [(x, y) for y in range(4, H - 4) for x in range(94, W - 4) if differs(px[x, y])]
    x0, x1 = min(p[0] for p in ink_at), max(p[0] for p in ink_at)
    y0, y1 = min(p[1] for p in ink_at), max(p[1] for p in ink_at)
    ink = max((px[p] for p in ink_at), key=lambda c: sum(abs(a - b) for a, b in zip(c, ground)))
    for y in range(y0 - 1, y1 + 2):
        for x in range(x0 - 1, x1 + 2):
            px[x, y] = ground
    font = ImageFont.truetype(FONT, round((y1 - y0 + 1) / 0.729))    # Liberation Sans: capital height 0.729 em
    left, top, right, _ = font.getbbox('RMX')
    ImageDraw.Draw(image).text(((x0 + x1 + 1) / 2 - (right - left) / 2 - left, y0 - top), 'RMX', font=font, fill=ink)
    return image


# The lettering. The firmware's captions are a 22 px Helvetica-like face, capitals 16 px tall; Liberation Sans has the
# same metrics. Each cell is ink_left px wider on the left than the pen and keyed (colour 0xf81f) where no ink falls,
# so letters whose ink overhangs their advance do not erase their neighbours; edge pixels are blended on the ground.
CHARS = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-*<>.:/%#()'
CELL_HEIGHT, BASELINE, INK_LEFT, KEY = 20, 17, 1, 0xf81f
GROUNDS = [((0, 0, 0), (255, 255, 255)),               # ink 0: light lettering on the row's dark faces
           ((0xde, 0xdb, 0xde), (0x28, 0x28, 0x28))]   # ink 1: dark lettering for a bright face


def glyph_atlas(path):
    font = ImageFont.truetype(FONT, 22)
    ascent = font.getmetrics()[0]
    cells, entries = [], []
    for c in CHARS:
        advance = round(font.getlength(c))
        left, _, right, _ = font.getbbox(c)
        width = max(advance, right) + INK_LEFT + 1 - min(0, left)
        mask = Image.new('L', (width, CELL_HEIGHT))
        ImageDraw.Draw(mask).text((INK_LEFT - min(0, left), BASELINE - ascent), c, font=font, fill=255)
        coverage = mask.load()
        pixels = b''
        for ground, ink in GROUNDS:
            for y in range(CELL_HEIGHT):
                for x in range(width):
                    a = coverage[x, y]
                    pixels += struct.pack('<H', KEY if not a else
                                          rgb565(*(round(g + (i - g) * a / 255) for g, i in zip(ground, ink))))
        entries.append((ord(c), width, advance))
        cells.append(pixels)
    header = b'RX3GLYF1' + struct.pack('<6H', CELL_HEIGHT, len(CHARS), len(GROUNDS), KEY, 6, INK_LEFT)
    header += b''.join(struct.pack('<I', g[0] << 16 | g[1] << 8 | g[2]) for g, _ in GROUNDS)
    offset = len(header) + 12 * len(CHARS)
    directory = b''
    for (code, width, advance), pixels in zip(entries, cells):
        directory += struct.pack('<4HI', code, width, advance, 0, offset)
        offset += len(pixels)
    with open(path, 'wb') as out:
        out.write(header + directory + b''.join(cells))


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    data = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    # The records of 0x1599 (STATUS selected) and 0x1598 (BEAT FX selected) in imagedata.dat 1.19.
    save_tab(reletter(native_tab(data, 0x3b64c)), out + '/tab-status.rgb565')
    save_tab(reletter(native_tab(data, 0x3b620)), out + '/tab-rmx.rgb565')
    glyph_atlas(out + '/glyphs.rgb565')


if __name__ == '__main__':
    main()
