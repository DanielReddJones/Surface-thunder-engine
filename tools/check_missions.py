import struct,sys,glob,collections,os
U=struct.unpack_from
r=collections.Counter();tags=collections.defaultdict(collections.Counter)
for f in sorted(glob.glob(sys.argv[1]+'/Maps.mgf/*.gmb')):
    d=open(f,'rb').read(); best=None
    for st in range(20,80):
        p=st;s=[]
        while p+8<=len(d):
            t,l=U('<2I',d,p)
            if t>0x40 or p+8+l>len(d): break
            s.append((t,l));p+=8+l
        if p==len(d) and s and (best is None or len(s)>len(best[1])): best=(st,s)
    print(os.path.basename(f),len(d),U('<I',d,4)[0],best and (best[0],len(best[1])),end=' | ')
    if best:
        for t,l in best[1]: tags[t][l]+=1
print(); print({k:dict(v.most_common(4)) for k,v in sorted(tags.items())})
