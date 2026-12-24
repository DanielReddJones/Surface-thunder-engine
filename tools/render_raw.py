import struct,sys,zlib
X,O=sys.argv[1:3]
def png(p,w,h,rgb):
    raw=b''.join(b'\0'+rgb[y*w*3:(y+1)*w*3] for y in range(h))
    c=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(p,'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+c(b'IDAT',zlib.compress(raw))+c(b'IEND',b''))
def c555(b):
    o=bytearray()
    for (v,) in struct.iter_unpack('<H',b): o+=bytes((((v>>10)&31)*255//31,((v>>5)&31)*255//31,(v&31)*255//31))
    return bytes(o)
def tiles(n,off,w,h,bpp=2):
    d=open(X+'/Objects.mgf/'+n,'rb').read()
    b=d[off:off+w*h*bpp]; b+=bytes(w*h*bpp-len(b)); return c555(b) if bpp==2 else bytes(x for v in b for x in (v,v,v))
import os
n,off,w,h,bpp,o=sys.argv[3],int(sys.argv[4],0),int(sys.argv[5]),int(sys.argv[6]),int(sys.argv[7]),sys.argv[8]
png(O+'/'+o,w,h,tiles(n,off,w,h,bpp))
