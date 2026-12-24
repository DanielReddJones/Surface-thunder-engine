"""Convert .npf models to glTF binary (.glb), strictly.

Usage: decode_models.py EXTRACTED_DIR OUTPUT_DIR [NAME ...]

Every byte range must be contiguous and every index in range, or it fails.
The game is left-handed (+X bow, +Y up, +Z left); glTF is right-handed, so Z is
negated. Raw flags and other game data are kept in glTF `extras`.
"""
import struct, sys, glob, os, zlib, json, collections
U = struct.unpack_from
FPS = 15  # ASSUMPTION for preview only: the real frame rate is set by the EXE
PIVOT, FRAME = 0x800, 0x40                                  # part flags
FLAT, TEXTURED, ALPHABLEND, KEYED, ADDITIVE, WRAP = 0x200, 0x400, 0x800, 0x1000, 0x10000, 0x40

def need(c, m):
    if not c: raise ValueError(m)

def unlz(d, p, n):
    w = bytearray(0x4000); wp = 0; out = bytearray()
    while len(out) < n:
        b = d[p]; p += 1; t = b >> 6
        if t == 3: k = b & 63; c = d[p:p+k]; p += k
        elif t == 1: c = bytes([d[p]])*(b & 63); p += 1
        elif t == 2: c = bytes([d[p+1]])*((b & 63) << 8 | d[p]); p += 2
        else:
            pos = (b & 63) << 8 | d[p]; c = bytearray()
            for i in range(d[p+1]):
                v = w[(pos+i) & 0x3fff]; c.append(v); w[(wp+i) & 0x3fff] = v
            p += 2
        for i, v in enumerate(c): w[(wp+i) & 0x3fff] = v
        wp = (wp+len(c)) & 0x3fff; out += c
    need(len(out) == n, 'texture overrun')
    return bytes(out), p

def parse(d):
    need(U('<2I', d) == (4, 960), 'version')
    n, m = U('<2I', d, 0x10c); p = 0x200 + 256*n; parts = []; mats = []
    for k in range(n):
        b = 0x200 + 256*k
        nf, nv, nt = U('<3I', d, b+0x30); fo, vo, io, to, tio = U('<5I', d, b+0x44)
        need((fo, vo, io) == (p, p+64*nf, p+64*nf+64*nv), 'part layout'); p = io + 12*nf
        if nt: need((to, tio) == (p, p+8*nt), 'uv layout'); p = tio + 12*nf
        q = dict(id=U('<h', d, b)[0], name=d[b+2:b+0x30].split(b'\0')[0].decode('latin1'),
                 flags=U('<I', d, b+0xa4)[0], kind=U('<I', d, b+0xbc)[0], pivot=U('<3f', d, b+0xd0),
                 bbox=U('<6f', d, b+0x64),
                 pos=[U('<3f', d, vo+64*i) for i in range(nv)], nrm=[U('<3f', d, vo+64*i+48) for i in range(nv)],
                 idx=U(f'<{3*nf}I', d, io), uv=[U('<2f', d, to+8*i) for i in range(nt)],
                 uvi=U(f'<{3*nf}I', d, tio) if nt else None,
                 mat=[U('<I', d, fo+64*i+8)[0] for i in range(nf)])
        need(all(i < nv for i in q['idx']) and all(i < m for i in q['mat']), 'index')
        need(not nt or all(i < nt for i in q['uvi']), 'uv index')
        parts.append(q)
    p += 65536  # software-renderer shading ramp: not needed, palettes are 24-bit
    for k in range(m):
        fl, col = U('<2I', d, p); p += 16; t = dict(flags=fl, colour=col, tex=None)
        if fl & TEXTURED:
            need(d[p:p+4] == b'lz77', 'texture magic')
            w, h, bpp, pitch, _, g = U('<6I', d, p+4); need(bpp == 1 and pitch == w and g & 8, 'texture type'); p += 64
            cnt = U('<H', d, p+2)[0]; pal = d[p+8:p+8+768]; p += 0x408
            px, p = unlz(d, p, w*h); need(cnt <= 256 and max(px) < cnt, f'colour {max(px)} of {cnt}')
            t['tex'] = (w, h, px, pal)
        mats.append(t)
    tail = 64 if U('<I', d, 0x184)[0] & 8 else 0  # BSP node, one model only
    need(len(d) == p + tail, f'end {p} of {len(d)}')
    return dict(flags=U('<I', d, 0x184)[0], source=d[12:268].split(b'\0')[0].decode('latin1'),
                bbox=U('<6f', d, 0x114), radius=U('<f', d, 0x12c)[0], parts=parts, mats=mats)

def png(w, h, rgba):
    raw = b''.join(b'\0' + rgba[y*w*4:(y+1)*w*4] for y in range(h))
    c = lambda t, d: struct.pack('>I', len(d))+t+d+struct.pack('>I', zlib.crc32(t+d))
    return (b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
            + c(b'IDAT', zlib.compress(raw)) + c(b'IEND', b''))

def rgba(t):
    w, h, px, pal = t['tex']; lut = []
    for i in range(256):
        c = pal[3*i:3*i+3]; a = 255
        if t['flags'] & KEYED and i == 0: c, a = b'\0\0\0', 0
        elif t['flags'] & ADDITIVE:  # glTF has no additive mode: approximate
            a = max(c); c = bytes(v*255//a for v in c) if a else b'\0\0\0'
        lut.append(bytes(c) + bytes([a]))
    return b''.join(lut[v] for v in px)

class GLB:
    def __init__(s): s.bin = bytearray(); s.j = dict(asset=dict(version='2.0', generator='decode_models.py'), bufferViews=[], accessors=[])
    def view(s, data, target=None):
        while len(s.bin) % 4: s.bin += b'\0'
        v = dict(buffer=0, byteOffset=len(s.bin), byteLength=len(data))
        if target: v['target'] = target
        s.bin += data; s.j['bufferViews'].append(v); return len(s.j['bufferViews'])-1
    def acc(s, rows, typ, target=34962, idx=False, bounds=False):
        n = dict(SCALAR=1, VEC2=2, VEC3=3)[typ]; flat = [x for r in rows for x in r] if n > 1 else list(rows)
        fmt = 'I' if idx else 'f'; a = dict(componentType=5125 if idx else 5126, count=len(flat)//n, type=typ)
        data = struct.pack(f'<{len(flat)}{fmt}', *flat); a['bufferView'] = s.view(data, 34963 if idx else target)
        if bounds:
            f = U(f'<{len(flat)}{fmt}', data); a['min'] = [min(f[i::n]) for i in range(n)]; a['max'] = [max(f[i::n]) for i in range(n)]
        s.j['accessors'].append(a); return len(s.j['accessors'])-1
    def save(s, path):
        for k in [k for k, v in s.j.items() if v == []]: del s.j[k]
        while len(s.bin) % 4: s.bin += b'\0'
        if s.bin: s.j['buffers'] = [dict(byteLength=len(s.bin))]
        j = json.dumps(s.j, separators=(',', ':')).encode(); j += b' '*(-len(j) % 4)
        body = struct.pack('<II', len(j), 0x4E4F534A) + j
        if s.bin: body += struct.pack('<II', len(s.bin), 0x004E4942) + bytes(s.bin)
        open(path, 'wb').write(struct.pack('<4sII', b'glTF', 2, 12+len(body)) + body)

flip = lambda v: (v[0], v[1], -v[2])

def mesh(g, m, q, frames=()):
    """Split a part by material; frames add morph targets sharing its topology."""
    prims = []
    for mi in sorted(set(q['mat'])):
        tex = m['mats'][mi]['tex']; key = {}; ind = []
        for f, fm in enumerate(q['mat']):
            if fm != mi: continue
            for c in range(3*f, 3*f+3):
                k = (q['idx'][c], q['uvi'][c] if q['uvi'] else -1); ind.append(key.setdefault(k, len(key)))
        ks = list(key); at = dict(POSITION=g.acc([flip(q['pos'][a]) for a, _ in ks], 'VEC3', bounds=True),
                                  NORMAL=g.acc([flip(q['nrm'][a]) for a, _ in ks], 'VEC3'))
        if tex and q['uvi']:  # stored as 16.16 fixed-point texels held in a float
            at['TEXCOORD_0'] = g.acc([(q['uv'][b][0]/65536/tex[0], q['uv'][b][1]/65536/tex[1]) for _, b in ks], 'VEC2')
        pr = dict(attributes=at, indices=g.acc(ind, 'SCALAR', idx=True), material=mi)
        if frames:
            sub = lambda x, y: (x[0]-y[0], x[1]-y[1], -(x[2]-y[2]))
            pr['targets'] = [dict(POSITION=g.acc([sub(f['pos'][a], q['pos'][a]) for a, _ in ks], 'VEC3', bounds=True),
                                  NORMAL=g.acc([sub(f['nrm'][a], q['nrm'][a]) for a, _ in ks], 'VEC3')) for f in frames]
        prims.append(pr)
    return dict(name=q['name'], primitives=prims)

def convert(m, path, name):
    g = GLB(); j = g.j; j.update(images=[], textures=[], samplers=[], materials=[], meshes=[], nodes=[], animations=[])
    for i, t in enumerate(m['mats']):
        f = t['flags']; pb = dict(metallicFactor=0, roughnessFactor=1)
        blend = 'additive' if f & ADDITIVE else 'alpha' if f & ALPHABLEND else 'key' if f & KEYED else 'opaque'
        if t['tex']:
            j['images'].append(dict(mimeType='image/png', bufferView=g.view(png(*t['tex'][:2], rgba(t)))))
            w = 10497 if f & WRAP else 33071; j['samplers'].append(dict(wrapS=w, wrapT=w))
            j['textures'].append(dict(source=len(j['images'])-1, sampler=len(j['samplers'])-1))
            pb['baseColorTexture'] = dict(index=len(j['textures'])-1)
        elif f & FLAT: pb['baseColorFactor'] = [(t['colour'] >> s & 255)/255 for s in (16, 8, 0)] + [1]
        mt = dict(name=f'{name}_{i}', pbrMetallicRoughness=pb, extras=dict(flags=hex(f), blend=blend))
        if blend == 'key': mt.update(alphaMode='MASK', alphaCutoff=.5)
        elif blend != 'opaque': mt['alphaMode'] = 'BLEND'
        j['materials'].append(mt)
    P = m['parts']; topo = lambda q: (q['idx'], q['uvi'], tuple(q['mat']), tuple(q['uv']), len(q['pos']))
    anim = len(P) > 1 and all(q['flags'] & FRAME for q in P); kind = 'static'
    if anim and len({topo(q) for q in P}) == 1:
        kind = 'morph'; n = len(P); j['meshes'].append(dict(mesh(g, m, P[0], P[1:]), weights=[0]*(n-1)))
        j['nodes'].append(dict(name=P[0]['name'], mesh=0))
        t = g.acc([k/FPS for k in range(n+1)], 'SCALAR', None, bounds=True)  # last key loops to frame 0
        w = g.acc([float(k % n == i+1) for k in range(n+1) for i in range(n-1)], 'SCALAR', None)
        j['animations'].append(dict(samplers=[dict(input=t, output=w, interpolation='LINEAR')], channels=[dict(sampler=0, target=dict(node=0, path='weights'))]))
    else:
        for k, q in enumerate(P):
            nd = dict(name=q['name'], extras=dict(id=q['id'], flags=hex(q['flags']), kind=hex(q['kind'])))
            if q['flags'] & PIVOT: nd['translation'] = list(flip(q['pivot']))
            if q['mat']: j['meshes'].append(mesh(g, m, q)); nd['mesh'] = len(j['meshes'])-1
            elif q['pos']: nd['extras']['points'] = [flip(v) for v in q['pos']]
            j['nodes'].append(nd)
        if anim:  # topology changes: show one node at a time
            kind = 'swap'; n = len(P); a = dict(samplers=[], channels=[])
            t = g.acc([k/FPS for k in range(n+1)], 'SCALAR', None, bounds=True)
            for k in range(n):
                o = g.acc([(1., 1., 1.) if x % n == k else (0., 0., 0.) for x in range(n+1)], 'VEC3', None)
                a['samplers'].append(dict(input=t, output=o, interpolation='STEP')); a['channels'].append(dict(sampler=k, target=dict(node=k, path='scale')))
                if k: j['nodes'][k]['scale'] = [0, 0, 0]
            j['animations'].append(a)
    j['scenes'] = [dict(nodes=list(range(len(j['nodes']))), extras=dict(source=m['source'], flags=hex(m['flags']), radius=m['radius']))]; j['scene'] = 0
    g.save(path); return kind

def main(X, O, *only):
    os.makedirs(O, exist_ok=True); st = collections.Counter(); bad = 0
    for f in sorted(glob.glob(X + '/Objects.mgf/*.npf')):
        n = os.path.basename(f)[:-4]
        if only and n not in only: continue
        try:
            m = parse(open(f, 'rb').read()); st[convert(m, f'{O}/{n}.glb', n)] += 1
            st['parts'] += len(m['parts']); st['faces'] += sum(len(q['mat']) for q in m['parts']); st['textures'] += sum(t['tex'] is not None for t in m['mats'])
        except (ValueError, struct.error, IndexError) as e: bad += 1; print('FAIL', n, repr(e))
    print(dict(st), 'failures', bad); return bad

if __name__ == '__main__': sys.exit(bool(main(*sys.argv[1:])))
