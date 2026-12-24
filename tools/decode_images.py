import struct,sys,glob,os,collections,zlib
X,O=sys.argv[1:3]; U=struct.unpack_from
def dec(d,p,n):
    w=bytearray(0x4000);wp=0;out=bytearray()
    while len(out)<n:
        b=d[p];p+=1;t=b>>6
        if t==3: k=b&63; c=d[p:p+k];p+=k
        elif t==1: k=b&63; c=bytes([d[p]])*k;p+=1
        elif t==2: k=((b&63)<<8)|d[p]; c=bytes([d[p+1]])*k;p+=2
        else:
            pos=((b&63)<<8)|d[p];k=d[p+1];p+=2;c=bytearray()
            for i in range(k):
                v=w[(pos+i)&0x3fff]; c.append(v); w[(wp+i)&0x3fff]=v
        for i,v in enumerate(c): w[(wp+i)&0x3fff]=v
        wp=(wp+len(c))&0x3fff; out+=c
    return bytes(out),p
def png(p,w,h,rgb):
    raw=b''.join(b'\0'+rgb[y*w*3:(y+1)*w*3] for y in range(h))
    c=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(p,'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+c(b'IDAT',zlib.compress(raw))+c(b'IEND',b''))
def c555(v): return bytes((((v>>10)&31)*255//31,((v>>5)&31)*255//31,(v&31)*255//31))
def main():
    for f in sorted(glob.glob(X+'/Pics.mgf/*.mgp')):
        d=open(f,'rb').read(); w,h,bpp,pitch,key,fl=U('<6I',d,4)
        o,p=dec(d,64,pitch*h); tail=len(d)-p; a=''
        if fl&0x20000: a,p=dec(d,p,w*h); tail=len(d)-p; a='alpha'
        print(os.path.basename(f),w,h,hex(fl),a,'leftover',tail)
        png(O+'/'+os.path.basename(f)+'.png',w,h,b''.join(c555(v) for v, in struct.iter_unpack('<H',o)))
    r=collections.Counter(); dims=collections.Counter(); ex=[];fl=collections.Counter()
    for f in sorted(glob.glob(X+'/Objects.mgf/*.npf')):
        d=open(f,'rb').read(); i=d.find(b'lz77'); k=0; bad=None;first=i;p=i
        try:
            while i>=0:
                w,h,bpp,pitch,key,flg=U('<6I',d,i+4)
                fl[bpp,hex(flg)]+=1
                o,p=dec(d,i+64+(0x408 if flg&8 else 0),pitch*h); k+=1
                if k==1: dims[w,h,bpp]+=1; tex=(o,w,h)
                j=d.find(b'lz77',p); 
                if j>=0: r['gap',j-p]+=1
                i=j
        except IndexError: bad='overrun'
        r['images',k]+=1; r['tail',len(d)-p if not bad else bad]+=1
        n=os.path.basename(f)
        if n in sys.argv[3:]:
            pal=[U('<H',d,first-16-1024+4*i)[0] for i in range(256)]
            o,w,h=tex; print(n,w,h,'n',k,'first',first,len(d)); png(O+'/'+n+'.png',w,h,b''.join(c555(pal[v]) for v in o))
    print(r.most_common(25)); print(dims.most_common(12)); print(fl)
main()
