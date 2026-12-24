import sys,struct,re,glob,os,uuid
d=open(sys.argv[1],'rb').read(); X=sys.argv[2]
G={'DirectDraw7':'15e65ec0-3b9c-11d2-b92f-00609797ea5b','DirectDraw4':'9c59509a-39bd-11d1-8c4a-00c04fd930c5','DirectDraw2':'b3a6f3e0-2b43-11cf-a2de-00aa00b93356','D3D7':'f5049e77-4861-11d2-a407-00a0c90629a8','D3D3':'bb223240-e72b-11d0-a9b4-00aa00c0993e','D3D7 HAL':'84e63de0-46aa-11cf-816f-0000c020156e','D3D7 TnLHAL':'f5049e78-4861-11d2-a407-00a0c90629a8','D3D RGB':'a4665c60-2673-11cf-a31a-00aa00b93356',
'CLSID_DirectInput':'25e609e0-b259-11cf-bfc7-444553540000','IDirectInput7A':'9a4cb684-236d-11d3-8e9d-00c04f6844ae','IDirectInput2A':'5944e662-aa8a-11cf-bfc7-444553540000','IDirectInputA':'89521360-aa8a-11cf-bfc7-444553540000','GUID_SysMouse':'6f1d2b60-d5a0-11cf-bfc7-444553540000',
'CLSID_DirectPlay':'d1eb6d20-8923-11d0-9d97-00a0c90a43cb','IDirectPlay4A':'0ab1c531-4745-11d1-a7a1-0000f803abfc','IDirectPlay3A':'133efe41-32dc-11d0-9cfb-00a0c90a43cb','DP TCPIP':'36e95ee0-8577-11cf-960c-0080c7534e82','DP IPX':'685bc400-9d2c-11cf-a9cd-00aa006886e3','CLSID_DirectPlayLobby':'2fe8f810-b2a5-11d0-a787-0000f803abfc',
'CLSID_DMPerformance':'d2ac2881-b39b-11d1-8704-00600893b1bd','DS3DBuffer':'279afa86-4981-11ce-a521-0020af0be560','DS3DListener':'279afa84-4981-11ce-a521-0020af0be560'}
for k,g in G.items():
    p=d.find(uuid.UUID(g).bytes_le)
    if p>=0: print('GUID',k,hex(0x400000+p))
print('lz77 imm',[hex(0x400000+m.start()) for m in re.finditer(b'lz77',d)])
for nm,h in (('gle','feaf9824'),('sai','5b3c1f82'),('npf/gmb','63efcdab'),('mgs','34de5178'),('mgfont','124ade29'),('geo','dd3254ff'),('snd','ce0101fa'),('MGFs',b'MGFs'.hex())):
    print(nm,[hex(0x400000+m.start()) for m in re.finditer(re.escape(bytes.fromhex(h)),d)])
for m in re.finditer(rb'[ -~]{4,}',d):
    s=m.group().decode()
    if re.search(r'(?i)\.dll|software\\|cd-?rom|mci|cdaudio|novideo|\.bik|registry|direct|track|:\\|usage|^-\w',s): print(hex(m.start()),s)
# referenced but absent assets
have={os.path.basename(f).lower() for f in glob.glob(X+'/*/*')}
def refs(b): return {m.group().decode().lower() for m in re.finditer(rb"[\w&'%-]+\.(?:npf|mgs|mgp|mgsnd|mgfont|fem|gle|sai|geo|gmb|mgtile|m2d|mgtext|bik|slg|pcx|wav|bmp|tga)",b,re.I)}
print('EXE missing',sorted(r for r in refs(d) if r not in have))
miss={}
for f in glob.glob(X+'/*/*'):
    if f.endswith('.mak'): continue
    for r in refs(open(f,'rb').read()):
        if r not in have: miss.setdefault(r,set()).add(os.path.basename(f))
from collections import Counter
print('asset missing by ext',Counter(r.rsplit('.')[-1] for r in miss)); print({k:sorted(v)[:3] for k,v in sorted(miss.items()) if not k.endswith('.pcx')})
s=set()
for f in glob.glob(X+'/Data.mgf/*ound.txt'):
    for m in re.finditer(r'Sample_\d+\s*=\s*(\S+)',open(f,encoding='latin1').read()): s.add(m.group(1).lower()+'.mgsnd')
print('sound missing',sorted(s-have))
