import struct,sys,glob,os,collections,re
X=sys.argv[1]; U=struct.unpack_from
def fs(p):
    for f in sorted(glob.glob(X+'/*/*')):
        if f.lower().endswith(p): yield os.path.basename(f),open(f,'rb').read()
print('## mgsnd'); c=collections.Counter()
for n,d in fs('.mgsnd'):
    h=U('<IIIIIHHHHI',d); c[(h[0],hex(h[1]),h[4],h[5],h[6],h[7],h[8],'trail',len(d)-40-h[3])]+=1
for k,v in c.items(): print(k,v)
print('## mgtext'); r=collections.Counter()
for n,d in fs('.mgtext'): r[len(d)-U('<I',d)[0]]+=1
print(r)
for e in ('.mgfont','.mgs','.geo','.mgtile'):
    r=collections.Counter(); m=collections.Counter()
    for n,d in fs(e): r[len(d)-U('<I',d)[0]]+=1; m['%08x'%U('<I',d,4)[0]]+=1
    print(e,r.most_common(6),dict(m))
print('geo dims',collections.Counter(U('<HH',d,16) for n,d in fs('.geo')))
print('## gmb')
r=collections.Counter(); 
for n,d in fs('.gmb'):
    p=0;k=0
    while p+20<=len(d):
        a,b,mg,v,sz=U('<5I',d,p)
        if mg!=0xabcdef63: break
        r[('hdr',a,b,hex(v))]+=1; k+=1; p+=sz
    r['chunks',k,'leftover',len(d)-p]+=1
print(r)
print('## npf'); r=collections.Counter(); src=collections.Counter()
for n,d in fs('.npf'):
    r[U('<3I',d)+('minus64k',)]+=1; s=d[12:268].split(b'\0')[0].decode('latin1'); src[s.rsplit('.')[-1].lower()]+=1
print(r,src)
print('## lz77')
for n,d in fs('.mgp'): print(n,len(d),U('<8I',d,4))
print('## gle')
op=collections.Counter();vv=collections.Counter();ok=0;t=0
for n,d in fs('.gle'):
    t+=1; vv[U('<2I',d,4)]+=1; cnt=U('<I',d,12)[0]
    # nodes: name[16]? find stride by START/next
    for m in re.finditer(rb'(?<![A-Z0-9 ])[A-Z][A-Za-z0-9 ]{1,15}(?=\0)',d): op[m.group().decode()]+=1
print(t,vv,len(op),op.most_common(130))
for n,d in fs('.sai'): print(n,[hex(x) for x in U('<4I',d)],len(d))
