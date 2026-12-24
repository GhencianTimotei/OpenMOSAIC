# The pedal's 3x3 grid as the app's icon
from PIL import Image, ImageDraw, ImageFilter
import os
A=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))+'/'
C=['DD6F1C','C63A3A','CB3A94','2F74D0',None,'8A56D0','2F9350','14858A','DD6F1C']
rgb=lambda h:tuple(int(h[i:i+2],16) for i in (0,2,4))
def draw(box,r):
    N=2048; im=Image.new('RGBA',(N,N),(0,0,0,0)); x0,x1=box; w=x1-x0
    g=Image.linear_gradient('L').resize((N,N)); bg=Image.composite(Image.new('RGBA',(N,N),(0x1b,0x1a,0x18,255)),Image.new('RGBA',(N,N),(0x3c,0x38,0x33,255)),g)
    m=Image.new('L',(N,N),0); ImageDraw.Draw(m).rounded_rectangle((x0,x0,x1-1,x1-1),r,fill=255); im.paste(bg,(0,0),m)
    pad=w*.15; t=(w-2*pad)/3; gap=t*.09
    sh=Image.new('RGBA',(N,N),(0,0,0,0)); sd=ImageDraw.Draw(sh); top=Image.new('RGBA',(N,N),(0,0,0,0)); d=ImageDraw.Draw(top)
    for i in range(9):
        a=x0+pad+i%3*t+gap; b=x0+pad+i//3*t+gap; s=t-2*gap; q=t*.17
        if C[i] is None:
            sd.ellipse((a,b+18,a+s,b+s+18),fill=(0,0,0,150)); d.ellipse((a,b,a+s,b+s),fill=(0xf4,0xef,0xe6,255)); continue
        c=rgb(C[i]); hi=tuple(int(v+(255-v)*.28) for v in c)
        sd.rounded_rectangle((a,b+18,a+s,b+s+18),q,fill=(0,0,0,150))
        d.rounded_rectangle((a,b,a+s,b+s),q,fill=hi+(255,)); d.rounded_rectangle((a,b+10,a+s,b+s),q,fill=tuple(int(v+(255-v)*.08) for v in c)+(255,))
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(16))); im.alpha_composite(top); return im
mac=draw((200,1848),370); ios=draw((0,2048),0).convert('RGB')
for p,src in (('macos',mac),('ios',ios)):
    d=A+p+'/Runner/Assets.xcassets/AppIcon.appiconset/'
    for f in os.listdir(d):
        if f.endswith('.png'):
            n=Image.open(d+f).size; src.resize(n,Image.LANCZOS).save(d+f)
