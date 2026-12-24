"""Verify the .mgText layout. Usage: check_text.py EXTRACTED_DIR"""
import struct,sys,glob
U=struct.unpack_from; ok=t=n=0
for f in glob.glob(sys.argv[1]+'/English.mgf/*.mgText'):
    d=open(f,'rb').read(); size,cnt,dirofs=U('<3I',d); t+=1; good=size+4==len(d)
    for i in range(cnt):
        id_,o=U('<2I',d,4+dirofs+8*i); n+=1
        # each string must start right after the directory or after a NUL
        good&= 4+o<len(d) and (4+o==4+dirofs+8*cnt or d[3+o]==0) and b'\0' in d[4+o:]
    ok+=good
print(f'{ok}/{t} files valid, {n} strings')
