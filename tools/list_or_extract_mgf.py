import struct,sys,os
f=open(sys.argv[1],'rb');h=f.read(24);n=struct.unpack_from('<I',h,12)[0];d=h+f.read(16*n+8192)
for i in range(n):
    no,sz,t,off=struct.unpack_from('<4I',d,24+16*i);nm=d[no:d.index(b'\0',no)].decode('latin1')
    f.seek(off);b=f.read(min(sz,44)); print(nm,sz,b[:4],struct.unpack_from('<IIIIII',b,4) if b[:3]==b'BIK' else '')
    if sys.argv[2:]: 
        f.seek(off); open(os.path.join(sys.argv[2],os.path.basename(nm)),'wb').write(f.read(sz))
