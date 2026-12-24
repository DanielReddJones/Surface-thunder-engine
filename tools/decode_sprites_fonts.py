"""Decode .mgs sprites and .mgFont fonts to RGBA PNGs, strictly.

Usage: decode_sprites_fonts.py EXTRACTED_DIR OUTPUT_DIR

Any stream that does not end exactly where the next one starts is an error.
Fonts are written as a 16-column glyph sheet plus a .json whose metrics are
[advance, x offset] per character, starting at character `first`.
"""
import struct, sys, glob, os, zlib, json, collections
U = struct.unpack_from
MGS, MGF = 0x7851DE34, 0x29DE4A12
HAS_PALETTE, HAS_ALPHA = 1, 8

def need(c, m):
    if not c: raise ValueError(m)

def rows(d, p, w, h):
    """Span-coded pixels -> ([(y, x, bytes)], end offset). See EXE 0x449be7."""
    out = []; y = 0
    while y < h:
        v, = U('<H', d, p); p += 2
        if v == 0xFFFF: y += 1                      # one empty row
        elif v == 0xFFFE:                           # n empty rows
            y += U('<H', d, p)[0]; p += 2
        else:                                       # one span starting at x=v
            cnt, = U('<H', d, p); p += 2
            need(cnt and v + cnt <= w, f'row {y}: x {v} count {cnt} width {w}')
            need(p + cnt <= len(d), 'truncated')
            out.append((y, v, d[p:p+cnt])); p += cnt + (cnt & 1); y += 1
    need(y == h, f'rows {y} != {h}')
    return out, p

def sprite(d, o, old=False):
    """Decode the sprite at offset o. old = headerless variant in 3 fonts."""
    b = d[o:]
    if old:
        size, flags = U('<II', b); w, h, typ, n = U('<4H', b, 16); dirofs, = U('<I', b, 28)
    else:
        size, magic, ver, flags = U('<4I', b); need(magic == MGS, 'magic')
        w, h, typ, n = U('<4H', b, 28); dirofs, = U('<I', b, 40)
    ents = [U('<IIi', b, dirofs + 12*i) for i in range(n)]
    p = dirofs + 12*n; frames = []
    for i, (z, po, ao) in enumerate(ents):
        need(po == p, f'frame {i} starts {po}, expected {p}')
        r, p = rows(b, po, w, h)
        a = None
        if ao > 0:
            need(ao == p, f'frame {i} alpha {ao}, expected {p}')
            a = []
            for _, _, px in r:
                a.append(b[p:p+len(px)]); p += len(px) + (len(px) & 1)
        frames.append((r, a))
    need(p == size, f'body ends {p}, size {size}')
    pal = None
    if flags & HAS_PALETTE:
        plen, = U('<I', b, size); q = b[size+4:]
        need(len(q) == plen, f'palette {plen} vs {len(q)}')
        if old: q = q[4:]
        else:
            need(plen == 8 + 3*U('<H', q, 2)[0], 'palette count'); q = q[8:]
        pal = [tuple(q[i:i+3]) for i in range(0, len(q), 3)]
    top = max((max(px) for r, _ in frames for _, _, px in r), default=0)
    need(pal and top < len(pal), f'index {top} outside palette {pal and len(pal)}')
    return dict(w=w, h=h, type=typ, flags=flags, frames=frames, pal=pal,
                extra=sorted({e[0] for e in ents}))

def blit(img, W, s, k, ox, oy):
    r, a = s['frames'][k]
    for j, (y, x, px) in enumerate(r):
        for i, v in enumerate(px):
            q = ((oy+y)*W + ox+x+i)*4
            # without an alpha stream, colour 0 is transparent
            img[q:q+4] = bytes(s['pal'][v]) + bytes([a[j][i] if a else 255*(v > 0)])

def png(path, w, h, img):
    raw = b''.join(b'\0' + img[y*w*4:(y+1)*w*4] for y in range(h))
    c = lambda t, d: struct.pack('>I', len(d))+t+d+struct.pack('>I', zlib.crc32(t+d))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
        + c(b'IDAT', zlib.compress(bytes(raw))) + c(b'IEND', b''))

def sheet(path, s, cols):
    n = len(s['frames']); cols = min(cols, n); W = cols*s['w']; H = -(-n//cols)*s['h']
    img = bytearray(W*H*4)
    for k in range(n): blit(img, W, s, k, k % cols*s['w'], k//cols*s['h'])
    png(path, W, H, img)

def font(d):
    old = U('<I', d, 4)[0] != MGF
    b = 4 if old else 12
    zero, flags = U('<II', d, b)
    first, last, count, height = U('<4H', d, b+8)
    mo, so = U('<II', d, b+16)
    need(mo == b+24 and so == mo + 4*count, 'font offsets')
    m = [U('<hh', d, mo+4*i) for i in range(count)]
    s = sprite(d, so, old)
    need(len(s['frames']) == count, 'glyph count')
    return dict(old=old, unk=zero, flags=flags, first=first, last=last, height=height, metrics=m), s

def main(X, O):
    bad = 0; st = collections.Counter()
    for sub in ('sprites', 'fonts'): os.makedirs(f'{O}/{sub}', exist_ok=True)
    for f in sorted(glob.glob(X+'/Sprites.mgf/*.mgs') + glob.glob(X+'/Fonts.MGF/*.mgFont')):
        d = open(f, 'rb').read(); n = os.path.basename(f)
        try:
            if n.endswith('.mgs'):
                s = sprite(d, 0); sheet(f'{O}/sprites/{n}.png', s, 8)
                st['sprite ok'] += 1; st['sprite frames'] += len(s['frames'])
            else:
                i, s = font(d); sheet(f'{O}/fonts/{n}.png', s, 16)
                inkw = [max([x+len(p) for _, x, p in fr[0]] or [0]) for fr in s['frames']]
                json.dump(dict(i, cell=[s['w'], s['h']], ink_width=inkw), open(f'{O}/fonts/{n}.json', 'w'))
                st['font ok'] += 1; st['glyphs'] += len(inkw)
                st['old font'] += i['old']
            st['type', s['type'], hex(s['flags']), tuple(s['extra'])] += 1
        except (ValueError, struct.error, IndexError) as e:
            bad += 1; print('FAIL', n, e)
    print(dict(st), 'failures', bad)
    return bad

if __name__ == '__main__': sys.exit(bool(main(*sys.argv[1:3])))
