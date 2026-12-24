"""Decode .geo terrain, .gmb missions and .gle scripts to JSON.

Usage: decode_missions.py EXTRACTED_DIR GAME_EXE OUTPUT_DIR
The EXE supplies the table of 45 terrain tile names; no code is copied.
"""
import struct, sys, glob, os, json, math
U = struct.unpack_from
CLIMATE = ['Tr', 'Ar', 'Te']  # tropical, arctic, temperate (EXE 0x439DA0, 0x439EC0)
text = lambda b: b.split(b'\0')[0].decode('latin1')

def tiles(exe):
    i = exe.find(b'Deep.npf\0')
    while exe[i+0x124:i+0x124+11] != b'Medium.npf\0':
        i = exe.find(b'Deep.npf\0', i+1)
        if i < 0: raise ValueError('tile table not found')
    out = []
    for k in range(45):
        o = i+0x124*k; a, _, _, _, wl, surf = U('<6I', exe, o+0x104)
        out.append(dict(name=text(exe[o:o+0x40]), opacity=a, depth=wl, surf=surf))
    return out

def geo(d):
    size, magic = U('<2I', d); w, h = U('<2h', d, 16); off, = U('<I', d, 0x418)
    if magic != 0xff5432dd or size != off+8*w*h or size != len(d): raise ValueError('geo header')
    c = [U('<If', d, off+8*i) for i in range(w*h)]
    if any(v & ~0x7fff for v, _ in c) or any((v & 0xfff) > 44 for v, _ in c): raise ValueError('geo cell')
    return dict(width=w, height=h, cells=[v for v, _ in c])

def records(d):
    zero, hs, magic, ver, size, count, _ = U('<7I', d)
    if zero or magic != 0xabcdef63 or ver != 0x10000000 or size != len(d): raise ValueError('gmb header')
    p = 8+hs; r = []
    while p < size:
        t, n = U('<2I', d, p); r.append((t, d[p+8:p+8+n])); p += 8+n
    if p != size or len(r) != count: raise ValueError('gmb records')
    head = dict(climate=U('<I', d, 44)[0], name=text(d[48:8+hs])) if hs >= 40 else {}
    return head, r

def weapon(b):
    v = U('<3f5i', b); return dict(velocity=v[0], sideRange=v[1], frontRange=v[2], type=v[3], reload=v[4], x5=v[5], damage=v[6], x7=v[7], model=text(b[32:]))

def field(o, t, b):
    if t == 3: o['order'], = U('<I', b)
    elif t == 4: o['area'] = U('<2f', b); o['script'] = text(b[8:])
    elif t == 5: o['kind'], o['side'], o['health'], o['flags'] = U('<4I', b); o['model'] = text(b[16:])
    elif t == 6: o['heading'], = U('<f', b)
    elif t == 7: o['wreck'] = text(b)
    elif t in (8, 9): o['main' if t == 8 else 'second'] = weapon(b)
    elif t == 10: o['size'] = U('<2f', b); o['x10'] = U('<2i', b, 8)
    elif t == 12: o['radii'] = U('<2f', b); o['motion'] = U('<2f3i', b, 8)
    elif t == 13: o['scriptGroup'], = U('<i', b); o['script'] = text(b[4:])
    elif t == 15: o['x15'] = U('<3i', b)
    elif t == 16: v = U('<2f3i2f', b); o['handling'] = v
    elif t == 2: o['area'] = U('<2f', b)
    elif t == 11: o['reveal'] = text(b)  # one record in one mission
    else: raise ValueError(f'tag {t}')

def templates(r):
    out = {}
    for t, b in r:
        if t == 14: cur = out[U('<I', b)[0]] = {}
        else: field(cur, t, b)
    return out

def mission(d, T):
    head, r = records(d); objs = []
    for t, b in r:
        if t == 1:
            x, y, z, cls, typ, grp, uid = U('<3f4I', b)
            objs.append(dict(json.loads(json.dumps(T[cls].get(typ, {}))), cls=cls, type=typ, group=grp, id=uid, pos=[x, y, z], known=typ in T[cls]))
        else: field(objs[-1], t, b)
    return dict(head, objects=objs)

def script(d):
    magic, ver, _, n = U('<4I', d)
    if magic != 0x2498affe or ver != 2: raise ValueError('gle header')
    p = 24; out = []
    for _ in range(n):
        e = d.index(b'\0', p); op = d[p:e].decode('latin1'); out.append([op, *U('<4i', d, e+1)]); p = e+17
    if any(not -1 <= x < n for o in out for x in o[3:]): raise ValueError('gle link')
    return out

def main(X, exe, O):
    os.makedirs(O, exist_ok=True); M = X+'/Maps.mgf/'; rd = lambda f: open(f, 'rb').read()
    tl = tiles(rd(exe)); T = [templates(records(rd(M+f'BShip{k}.gmb'))[1]) for k in ('Waypoint', 'Ship', 'Static', 'Trigger')]
    S = {}
    for f in glob.glob(X+'/ai.mgf/*.gle'): S[os.path.basename(f)[:-4].lower()] = script(rd(f))
    miss = set(); n = objs = unk = 0; models = {os.path.basename(f).lower() for f in glob.glob(X+'/Objects.mgf/*.npf')}
    for f in sorted(glob.glob(M+'msn*.gmb')):
        b = os.path.basename(f)[:-4]; m = mission(rd(f), T); g = next((p for p in (f'{M}{b}.geo', f'{M}{b[:5]}-00.geo') if os.path.exists(p)), None)
        m['terrain'] = geo(rd(g)) if g else None; m['tiles'] = tl; m['prefix'] = CLIMATE[m['climate']]
        used = {o['script'].lower() for o in m['objects'] if o.get('script')} | {'lifeboat'}; miss |= used-S.keys(); m['scripts'] = {k: S[k] for k in used & S.keys()}
        unk += sum(not o['known'] for o in m['objects']); miss |= {o['model'] for o in m['objects'] if o.get('model') and o['model'].lower() not in models}
        json.dump(m, open(f'{O}/{b}.json', 'w'), separators=(',', ':'), sort_keys=True); n += 1; objs += len(m['objects'])
    for f in glob.glob(M+'*.geo'): geo(rd(f))
    json.dump([{str(k): v for k, v in t.items()} for t in T], open(O+'/templates.json', 'w'), separators=(',', ':'), sort_keys=True)
    print(n, 'missions', objs, 'objects', len(S), 'scripts; objects without a template', unk, '; missing files', sorted(miss))

if __name__ == '__main__': main(*sys.argv[1:])
