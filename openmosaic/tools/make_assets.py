#!/usr/bin/env python3
"""Pictures of the modules and lettering for the pedal's screen, as C.

  cd app && flutter test tool/sheet_test.dart --dart-define=OUT=/tmp/sheet.png --dart-define=FACES=/tmp/faces
  python3 openmosaic/tools/make_assets.py /tmp/faces <folder with Roboto*.ttf>

Roboto (Apache License 2.0) comes with Flutter: bin/cache/artifacts/material_fonts.
"""
import glob, os, sys
from PIL import Image, ImageDraw, ImageFont
faces, fonts = sys.argv[1:3]
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'ui')
def arr(b): return '\n'.join(' ' + ''.join('%d,' % v for v in b[i:i+32]) for i in range(0, len(b), 32))
c565 = lambda r, g, b: (min(r + 4, 255) & 0xf8) << 8 | (min(g + 2, 255) & 0xfc) << 3 | min(b + 4, 255) >> 3
total = 0
with open(out + '/om_faces.c', 'w') as f:
    f.write('/* Made by tools/make_assets.py from the app\'s drawings. Do not edit. */\n#include "om_gfx.h"\n')
    names = []
    for p in sorted(glob.glob(faces + '/*.png')):
        n = os.path.basename(p)[:-4]; v = n.replace('.', '_')
        im = Image.open(p).convert('RGB'); im = im.resize((im.width // 4, im.height // 4), Image.LANCZOS)
        q = im.quantize(255, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE); pal = (q.getpalette() + [0] * 768)[:768]
        f.write('static const uint16_t p_%s[256] = {\n%s\n};\n' % (v, arr([c565(*pal[i*3:i*3+3]) for i in range(256)])))
        f.write('static const uint8_t b_%s[] = {\n%s\n};\n' % (v, arr(list(q.tobytes()))))
        names.append((n, v, im.width, im.height)); total += im.width * im.height + 512
    f.write('const om_image_t om_faces[] = {\n' + ''.join('    { "%s", %d, %d, p_%s, b_%s },\n' % (n, w, h, v, v) for n, v, w, h in names) + '    { 0 } };\n')
ALL = ''.join(map(chr, range(32, 127)))
with open(out + '/om_fonts.c', 'w') as f:
    f.write('/* Roboto, Copyright Google, Apache License 2.0. Made by tools/make_assets.py. Do not edit. */\n#include "om_gfx.h"\n')
    for name, file, size, chars in (('om_f10', 'RobotoCondensed-Bold.ttf', 11, ALL), ('om_f13', 'RobotoCondensed-Bold.ttf', 14, ALL), ('om_f17', 'RobotoCondensed-Bold.ttf', 18, ALL), ('om_f26', 'RobotoCondensed-Bold.ttf', 27, ALL), ('om_f90', 'Roboto-Black.ttf', 92, '#ABCDEFG')):
        t = ImageFont.truetype(os.path.join(fonts, file), size); asc, desc = t.getmetrics(); data = []; g = []
        cap = -t.getbbox('H', anchor='ls')[1]
        for ch in ALL:
            if ch not in chars: g.append((0, 0, 0, 0, 0, 0)); continue
            x0, y0, x1, y1 = t.getbbox(ch, anchor='ls'); w, h = max(x1 - x0, 0), max(y1 - y0, 0)
            g.append((len(data), w, h, x0, y0 + cap, round(t.getlength(ch))))
            if not w or not h: continue
            im = Image.new('L', (w, h)); ImageDraw.Draw(im).text((-x0, -y0), ch, 255, t, anchor='ls'); px = [min(15, (v + 8) // 17) for v in im.tobytes()]
            if len(px) & 1: px.append(0)
            data += [px[i] << 4 | px[i + 1] for i in range(0, len(px), 2)]
        f.write('static const uint8_t d_%s[] = {\n%s\n};\n' % (name, arr(data)))
        f.write('static const om_glyph_t g_%s[95] = {\n%s\n};\n' % (name, '\n'.join(' { %d, %d, %d, %d, %d, %d },' % e for e in g)))
        f.write('const om_font_t %s = { %d, g_%s, d_%s };\n' % (name, cap, name, name)); total += len(data) + 95 * 12
print('%d bytes' % total)
