"""Validate .glb files by reading them back, and draw a contact sheet.

Usage: preview_models.py MODELS_DIR OUT.png [NAME[@FRAME] ...]
With no names it only validates every file.
"""
import struct, sys, json, zlib, glob, math, os
U = struct.unpack_from

def load(path):
    d = open(path, 'rb').read(); mg, v, L = U('<4sII', d); assert mg == b'glTF' and v == 2 and L == len(d) and L % 4 == 0
    jl, jt = U('<II', d, 12); assert jt == 0x4E4F534A; j = json.loads(d[20:20+jl]); p = 20+jl; b = b''
    if p < L: bl, bt = U('<II', d, p); assert bt == 0x4E4942 and p+8+bl == L; b = d[p+8:]
    def acc(i):
        a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]; n = dict(SCALAR=1, VEC2=2, VEC3=3)[a['type']]
        assert v['byteOffset'] % 4 == 0 and v['byteOffset']+v['byteLength'] <= len(b) and v['byteLength'] == 4*n*a['count']
        f = U(f"<{n*a['count']}{'I' if a['componentType'] == 5125 else 'f'}", b, v['byteOffset'])
        assert a['componentType'] == 5125 or all(map(math.isfinite, f))
        return f if n == 1 else [f[k:k+n] for k in range(0, len(f), n)]
    def img(i):
        v = j['bufferViews'][j['images'][i]['bufferView']]; q = b[v['byteOffset']:v['byteOffset']+v['byteLength']]
        assert q[:8] == b'\x89PNG\r\n\x1a\n'; w, h = U('>II', q, 16); n, = U('>I', q, 33); r = zlib.decompress(q[41:41+n]); assert len(r) == h*(4*w+1)
        return w, h, b''.join(r[y*(4*w+1)+1:(y+1)*(4*w+1)] for y in range(h))
    return j, acc, img

def tris(j, acc, frame):
    for k, nd in enumerate(j['nodes']):
        if 'mesh' not in nd: continue
        me = j['meshes'][nd['mesh']]; sw = j.get('animations') and 'weights' not in me
        if sw and k != frame: continue
        T = nd.get('translation', (0, 0, 0))
        for pr in me['primitives']:
            P = acc(pr['attributes']['POSITION']); N = acc(pr['attributes']['NORMAL']); I = acc(pr['indices'])
            t = pr['attributes'].get('TEXCOORD_0'); t = acc(t) if t is not None else [(0, 0)]*len(P)
            assert len(P) == len(N) == len(t) and max(I) < len(P)
            for g in pr.get('targets', []): assert len(acc(g['POSITION'])) == len(P) == len(acc(g['NORMAL']))
            if frame and pr.get('targets'):
                g = pr['targets'][frame-1]; P = [tuple(map(sum, zip(a, b))) for a, b in zip(P, acc(g['POSITION']))]; N = [tuple(map(sum, zip(a, b))) for a, b in zip(N, acc(g['NORMAL']))]
            P = [(a+T[0], b+T[1], c+T[2]) for a, b, c in P]
            for i in range(0, len(I), 3): yield pr['material'], [(P[q], N[q], t[q]) for q in I[i:i+3]]

def draw(path, frame, S, az=-50, el=28):
    j, acc, img = load(path); T = list(tris(j, acc, frame)); px = [(58, 78, 98)]*(S*S); z = [-1e9]*(S*S)
    if not T: return px
    a, e = math.radians(az), math.radians(el)
    X = (math.cos(a), 0, -math.sin(a)); B = (math.sin(a)*math.cos(e), math.sin(e), math.cos(a)*math.cos(e))  # right, toward viewer
    Y = (B[1]*X[2]-B[2]*X[1], B[2]*X[0]-B[0]*X[2], B[0]*X[1]-B[1]*X[0])
    dot = lambda u, v: u[0]*v[0]+u[1]*v[1]+u[2]*v[2]
    V = [[(dot(p, X), dot(p, Y), dot(p, B)) for p, _, _ in t] for _, t in T]
    xs = [v[0] for t in V for v in t]; ys = [v[1] for t in V for v in t]
    s = .94*S/max(max(xs)-min(xs), max(ys)-min(ys), 1e-6); cx, cy = (max(xs)+min(xs))/2, (max(ys)+min(ys))/2
    M = []
    for m in j['materials']:
        t = m['pbrMetallicRoughness']; i = t.get('baseColorTexture')
        M.append((img(j['textures'][i['index']]['source']) if i else None, t.get('baseColorFactor', (1, 1, 1, 1)), m['extras']['blend'], j['samplers'][i['index']]['wrapS'] == 10497 if i else 0))
    order = sorted(range(len(T)), key=lambda q: (M[T[q][0]][2] in ('additive', 'alpha'), sum(v[2] for v in V[q])))
    lit = (.35, .85, .4)
    for q in order:
        mi, t = T[q]; tex, col, bl, wr = M[mi]
        (x0, y0, z0), (x1, y1, z1), (x2, y2, z2) = [(S/2+(v[0]-cx)*s, S/2-(v[1]-cy)*s, v[2]) for v in V[q]]
        D = (x1-x0)*(y2-y0)-(x2-x0)*(y1-y0)
        if abs(D) < 1e-9 or (D > 0 and bl == 'opaque'): continue  # CCW front faces (screen Y is down)
        sh = [min(1, .45+.6*max(0, dot(n, lit))) for _, n, _ in t]
        for yy in range(max(0, int(min(y0, y1, y2))), min(S, int(max(y0, y1, y2))+2)):
            for xx in range(max(0, int(min(x0, x1, x2))), min(S, int(max(x0, x1, x2))+2)):
                a1 = ((xx+.5-x0)*(y2-y0)-(x2-x0)*(yy+.5-y0))/D; a2 = ((x1-x0)*(yy+.5-y0)-(xx+.5-x0)*(y1-y0))/D; a0 = 1-a1-a2
                if a0 < 0 or a1 < 0 or a2 < 0: continue
                k = yy*S+xx; zz = a0*z0+a1*z1+a2*z2
                if zz < z[k]: continue
                c = [255*v for v in col]
                if tex:
                    w, h, d = tex; u = a0*t[0][2][0]+a1*t[1][2][0]+a2*t[2][2][0]; v = a0*t[0][2][1]+a1*t[1][2][1]+a2*t[2][2][1]
                    u, v = int(u*w), int(v*h); u, v = (u % w, v % h) if wr else (min(max(u, 0), w-1), min(max(v, 0), h-1)); c = d[4*(v*w+u):4*(v*w+u)+4]
                if bl == 'key' and c[3] < 128: continue
                l = a0*sh[0]+a1*sh[1]+a2*sh[2] if bl != 'additive' else 1; o = px[k]; al = c[3]/255
                if bl == 'additive': px[k] = tuple(min(255, int(o[i]+c[i]*al)) for i in range(3))
                elif bl == 'alpha': px[k] = tuple(int(o[i]*(1-al*.5)+c[i]*l*al*.5) for i in range(3))
                else: px[k] = tuple(int(c[i]*l) for i in range(3)); z[k] = zz
    return px

def main(D, O, *names):
    n = f = 0
    for g in glob.glob(D+'/*.glb') if not names else []:
        j, acc, img = load(g); n += 1; f += sum(1 for _ in tris(j, acc, 0)) if not j.get('animations') else 0
        for i in range(len(j['images']) if 'images' in j else 0): img(i)
        for a in j.get('animations', []):
            for s in a['samplers']: assert len(acc(s['input'])) and acc(s['output'])
    if not names: print('valid files', n, 'static faces', f); return
    S = 170; C = 6; R = -(-len(names)//C); W = S*C; out = bytearray(W*S*R*3)
    for q, nm in enumerate(names):
        nm, _, fr = nm.partition('@'); p = draw(f'{D}/{nm}.glb', int(fr or 0), S)
        for y in range(S):
            o = ((q//C*S+y)*W + q % C*S)*3; out[o:o+3*S] = b''.join(bytes(c) for c in p[y*S:(y+1)*S])
    raw = b''.join(b'\0'+out[y*W*3:(y+1)*W*3] for y in range(S*R)); c = lambda t, d: struct.pack('>I', len(d))+t+d+struct.pack('>I', zlib.crc32(t+d))
    open(O, 'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR', struct.pack('>IIBBBBB', W, S*R, 8, 2, 0, 0, 0))+c(b'IDAT', zlib.compress(raw))+c(b'IEND', b''))

if __name__ == '__main__': main(*sys.argv[1:])
