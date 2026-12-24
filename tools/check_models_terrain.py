import struct,sys,glob,os,collections
X=sys.argv[1];U=struct.unpack_from
def fs(p):
    for f in sorted(glob.glob(X+'/*/*')):
        if f.lower().endswith(p): yield os.path.basename(f),open(f,'rb').read()
# NPF: geometry offsets, counts, invariants
c=collections.Counter(); fr=collections.Counter(); mx=(0,'')
for n,d in fs('.npf'):
    i=d.find(b'lz77'); nmesh,nfr=U('<2I',d,0x10c)[0:2]; c['field10c,110',U('<2I',d,0x10c)]+=1
    # find mesh record offsets
    nf,nv,nw=U('<3I',d,0x230); off=U('<6I',d,0x240)
    ok = off[1]-off[0]==0x300 and off[3]-off[2]==64*nv 
    ok2= off[2]-off[1]==64*nf and off[5]-off[4]==8*nw
    c['geom',ok,ok2]+=1
    c['ramp@',i-16-65536 - (off[5]+12*((off[4]-off[3])//12)+0)]+=1
print(c.most_common(16))
# mgs
c=collections.Counter()
for n,d in fs('.mgs'): 
    c[U('<3I',d,4)[1:],hex(U('<I',d,12)[0]),U('<I',d,16)[0]]+=1
print('mgs',c.most_common(12))
# geo: 32-byte header/4096 cells of 8?
for n,d in list(fs('.geo'))[:1]+[x for x in fs('.geo') if x[0]=='msn01-00.geo']:
    print(n,(len(d)-1052)/4096, len(d)); 
    for st in (0x41c,0x1c+1024): print(d[st:st+64].hex(' ',4))
    print(d[0x1c+0x3000:0x1c+0x3040].hex(' ',4)); print(d[-1100:-1000].hex(' ',4))
for n,d in fs('.mgtile'): print(n,U('<4I',d),U('<IHH',d,16),d.find(b'lz77'),d.count(b'lz77'), len(d)-0x670, (len(d)-0x670)/4096)
for n,d in fs('.m2d'): print(n,U('<I',d),d.count(b'lz77'))
