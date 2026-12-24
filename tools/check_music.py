import struct,sys
f=open(sys.argv[1],'rb');h=f.read(24);n=struct.unpack_from('<I',h,12)[0];d=f.read(16*n)
for i in range(n):
    no,sz,t,off=struct.unpack_from('<4I',d,16*i);f.seek(off);b=f.read(40);v=struct.unpack_from('<IIIIIHHHHI',b);print(sz,sz-40-v[3],hex(v[1]),v[4:9])
