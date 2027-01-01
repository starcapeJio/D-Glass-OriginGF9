"""Create local 2-bit glyphs from fonts supplied by the builder."""
from pathlib import Path
import argparse
from PIL import Image, ImageFont, ImageDraw

root = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("cjk", help="CJK TrueType/OpenType font")
parser.add_argument("--latin", help="optional Latin font")
args = parser.parse_args()
latin = args.latin or args.cjk
lines = ['#pragma once', '#include "font_types.h"']


def pack(image, bits):
    step = 8 // bits
    values = [round(x*((1 << bits)-1)/255) for x in image.tobytes()]
    values += [0]*(-len(values) % step)
    return [sum(values[i+j] << (8-bits*(j+1)) for j in range(step))
            for i in range(0, len(values), step)]


def glyph(font, ch, buf, bias=0):
    im = Image.new("L", (32, 32))
    ImageDraw.Draw(im).text((4, 19), ch, font=font, anchor="ls", fill=255)
    box = im.getbbox()
    x, y = 0, 0
    w, h = 0, 0
    at = len(buf)
    if at >= 8192:
        raise ValueError("glyph offset exceeds 13 bits")
    if box:
        im = im.crop(box)
        w, h = min(im.width, 15), min(im.height, 16)
        w = max(w, bias)
        buf.extend(pack(im.resize((w, h)), 2))
        x = min(2, max(-1, box[0]-4))
        y = max(0, box[1]-3)
    elif bias:
        raise ValueError("missing CJK glyph: "+ch)
    adv = min(16, max(1, round(font.getlength(ch))))
    return at | ((w-bias)<<13) | ((h%16)<<17) | ((x+1)<<21) | (y<<23) | ((adv-1)<<28)


def array(kind, name, values):
    lines.append('static const '+kind+' '+name+'[] = {')
    for i in range(0, len(values), 16):
        lines.append(','.join(map(str, values[i:i+16]))+',')
    lines.append('};')


ab, cb = [], []
small = ImageFont.truetype(latin, 13)
large = ImageFont.truetype(latin, 16)
han = ImageFont.truetype(args.cjk, 13)
array('u32', 'ascii_index', [glyph(small, chr(i), ab) for i in range(32,127)])
array('u32', 'large_digits', [glyph(large, ch, ab) for ch in '0123456789'])
array('u8', 'ascii_data', ab)
chars = sorted(set((root/'glyphs.txt').read_text(encoding='utf8').strip()))
entries = []
for ch in chars:
    v = glyph(han, ch, cb, 2)
    entries.append('{%d,%d,%d}' % (ord(ch), v & 65535, v >> 16))
array('zp_cjk_glyph_t', 'han_index', entries)
array('u8', 'han_data', cb)
lines.extend([
    'static const zp_font_t ZP_FONT_SM={19,16,%d,ascii_index,ascii_data,han_index,han_data};'%len(chars),
    '#define ZP_FONT_MD ZP_FONT_SM',
    'static const zp_font_t film_font={19,16,0,ascii_index,ascii_data,0,0};',
    '#define ZP_STAR_SZ 13'])
for state in ('ON', 'OFF'):
    im = Image.new('L', (52,52))
    points = [(26,1),(33,18),(51,19),(37,31),(41,50),(26,40),(11,50),(15,31),(1,19),(19,18)]
    ImageDraw.Draw(im).polygon(points, fill=255 if state=='ON' else 0, outline=255, width=4)
    array('u8','ZP_ICON_STAR_'+state,pack(im.resize((13,13),Image.Resampling.LANCZOS),4))
(root/'zpitt_font.h').write_text('\n'.join(lines)+'\n', encoding='ascii')
