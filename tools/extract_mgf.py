import struct,sys,os,glob,collections,datetime
src,out=sys.argv[1:3]
tot=collections.defaultdict(lambda:[0,0,collections.Counter(),collections.Counter()])
for f in sorted(glob.glob(src+'/*.[mM][gG][fF]')):
    d=open(f,'rb').read(); b=os.path.basename(f)
    mg,a,v,fs,n,ds,do=struct.unpack_from('<4sHHIIII',d,0)
    ents=[]
    for i in range(n):
        no,sz,t,off=struct.unpack_from('<4I',d,do+16*i)
        nm=d[no:d.index(b'\0',no)].decode('latin1'); ents.append((off,sz,nm,t))
    s=sorted(ents); gaps=0; ov=0; p=ds
    for off,sz,nm,t in s:
        if off>p: gaps+=off-p
        if off<p: ov+=1
        p=off+sz
    ts=[e[3] for e in ents]
    print(b,'ver',a,v,'sizeOK',fs==len(d),'n',n,'dirOK',do==24,'gaps',gaps,'overlaps',ov,'tail',len(d)-p,'dup',n-len({e[2].lower() for e in ents}),datetime.datetime.fromtimestamp(min(ts),datetime.UTC).date(),datetime.datetime.fromtimestamp(max(ts),datetime.UTC).date())
    od=os.path.join(out,b); os.makedirs(od,exist_ok=True)
    for off,sz,nm,t in ents:
        safe=nm.replace('\\','__').replace('/','__')
        assert safe not in('.','..')
        c=d[off:off+sz]; open(os.path.join(od,safe),'wb').write(c)
        e=nm.rsplit('.',1)[-1].lower() if '.' in nm else '(none)'
        r=tot[e]; r[0]+=1;r[1]+=sz;r[2][c[:4]]+=1;r[3][b]+=1
print()
for e,r in sorted(tot.items(),key=lambda x:-x[1][1]): print(e,r[0],r[1],dict(r[2].most_common(5)),dict(r[3]))
