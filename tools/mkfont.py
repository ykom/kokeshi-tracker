# renders the two small fonts: python3 tools/mkfont.py DejaVuSansMono.ttf
import sys
from PIL import Image, ImageDraw, ImageFont
for path, name, size, w, h, base in (('src/smallfont.h', 'SF', 16, 10, 24, 18), ('src/tinyfont.h', 'TF', 11, 7, 14, 11)):
    f = ImageFont.truetype(sys.argv[1], size); out = []
    for c in range(33, 127):
        im = Image.new('L', (w, h), 0); ImageDraw.Draw(im).text((0, base), chr(c), font=f, fill=255, anchor='ls'); out.append('{' + ','.join(map(str, im.tobytes())) + '}')
    open(path, 'w').write('/* DejaVu Sans Mono rendered to %dx%d alpha cells by tools/mkfont.py */\nstatic const unsigned char %s[94][%d]={\n%s};\n' % (w, h, name, w * h, ',\n'.join(out)))
