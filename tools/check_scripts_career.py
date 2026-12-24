import struct,sys,glob,os,collections
X=sys.argv[1];U=struct.unpack_from
# gmb TLV walk from several candidate starts
for st in (24,28,32,36,40):
    ok=0
    for f in glob.glob(X+'/Maps.mgf/*.gmb'):
        d=open(f,'rb').read();p=st
        while p+8<=len(d):
            t,l=U('<2I',d,p)
            if l>len(d) or t>0x1000: break
            p+=8+l
        ok+=p==len(d)
    print('gmb start',st,ok,'/34')
tags=collections.Counter()
for f in glob.glob(X+'/Maps.mgf/*.gmb'):
    d=open(f,'rb').read();h=U('<I',d,4)[0]
    for p0 in (h,):
        p=p0;good=0
        while p+8<=len(d):
            t,l=U('<2I',d,p)
            if l>len(d) or t>0x1000: break
            tags[t]+=1;p+=8+l
        tags['end',p==len(d)]+=1
print(tags.most_common(30))
# buc TLV
d=open(sys.argv[2],'rb').read();p=0
while p+8<=len(d):
    t,l=U('<2I',d,p);print(hex(t),l,end='; ');p+=8+l
print('buc end',p==len(d))
# gle opcode->node size
sz=collections.defaultdict(collections.Counter)
import re
for f in glob.glob(X+'/ai.mgf/*.gle'):
    d=open(f,'rb').read(); ps=[m.start() for m in re.finditer(rb'(?<![A-Za-z0-9 ])[A-Z][A-Za-z0-9 ]{1,15}(?=\0)',d)]
    n=U('<I',d,12)[0]; sz['count match'][len(ps)-n]+=1
    for a,b in zip(ps,ps[1:]+[len(d)]): sz[d[a:a+16].split(b'\0')[0].decode()][b-a]+=1
print({k:dict(v) for k,v in list(sz.items())[:14]})
# unique ops
gl=set(sz)-{'count match'};print(len(gl))
