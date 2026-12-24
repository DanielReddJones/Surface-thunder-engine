"""Contact sheet of all sprites, and sample text laid out like the game.
Usage: preview_sprites_fonts.py EXTRACTED_DIR OUTPUT_DIR"""
import sys,os,importlib.util
sp=importlib.util.spec_from_file_location('m',os.path.join(os.path.dirname(os.path.abspath(__file__)),'decode_sprites_fonts.py'));m=importlib.util.module_from_spec(sp);sp.loader.exec_module(m)
X,S=sys.argv[1:3]
def canvas(W,H,c=(70,90,110)): return bytearray(bytes(c+(255,))*(W*H))
def over(img,W,H,s,k,ox,oy):
    r,a=s['frames'][k]
    for j,(y,x,px) in enumerate(r):
        for i,v in enumerate(px):
            A=a[j][i] if a else 255*(v>0); X_,Y=ox+x+i,oy+y
            if 0<=X_<W and 0<=Y<H:
                q=(Y*W+X_)*4
                for c in range(3): img[q+c]=(s['pal'][v][c]*A+img[q+c]*(255-A))//255
# sprites
W,H=900,1112;img=canvas(W,H);x=y=rowh=0
import glob
for f in sorted(glob.glob(X+'/Sprites.mgf/*.mgs')):
    s=m.sprite(open(f,'rb').read(),0)
    for k in range(len(s['frames'])):
        if x+s['w']>W: x=0;y+=rowh+3;rowh=0
        over(img,W,H,s,k,x,y);x+=s['w']+3;rowh=max(rowh,s['h'])
m.png(S+'/preview_sprites.png',W,H,img); print('used height',y+rowh)
# text
W,H=900,640;img=canvas(W,H);y=4
for n in ('Tahoma10Reg','Century_Gothic14Bold','Tahoma18Bold','Impact22RegItalic','Stencil24Reg','ImpactRegular16','ImpactRegular16glow','ImpactRegular20','ImpactRegular26MO','ImpactRegular26ME','ImpactRegular40','ImpactRegular40Outline'):
    i,s=m.font(open(f'{X}/Fonts.MGF/{n}.mgFont','rb').read())
    for x in (8,):
        for ch in b'Surface Thunder 0123':
            g=ch-i['first'];w,b=i['metrics'][g]
            over(img,W,H,s,g,x+b,y); x+=w
    y+=s['h']+4
m.png(S+'/preview_text.png',W,H,img)
