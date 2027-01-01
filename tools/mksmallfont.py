# renders the small 10x24 font (DejaVu Sans Mono) used for help texts
import sys
from PIL import Image,ImageDraw,ImageFont
f=ImageFont.truetype(sys.argv[1],16); out=[]
for c in range(33,127):
    im=Image.new('L',(10,24),0); ImageDraw.Draw(im).text((0,18),chr(c),font=f,fill=255,anchor='ls'); out.append('{'+','.join(map(str,im.tobytes()))+'}')
open('src/smallfont.h','w').write('static const unsigned char SF[94][240]={\n%s};\n'%',\n'.join(out))
