# Puts disc and ring of the converted Isekai Hero cuirasses (Sovereign, Fallen Star) back. Not part of the mod.
# The converter moves far points with the body; these hang free on their "... Sun" bone. Every point on that bone gets
# position, normal and tangent of the source mesh, and no body slider moves it. Run it after every new conversion of these
# two cuirasses (changed sources or a forced run); a second run changes nothing. It takes the newest files of each set.
#   python tools/isekai_keepsun.py <Isekai Hero mod folder> <output mod folder with meshes\!UBEGen>
import glob, os, struct, sys
import numpy as np
SUN = {'sovereign': 'Sovereign Sun', 'fallenstar': 'FallenStar Sun'}
src, out = sys.argv[1:3]
U = lambda b, o: struct.unpack_from('<I', b, o)[0]
I = lambda b, o: struct.unpack_from('<i', b, o)[0]
class Nif:
    def __init__(s, path):
        d = open(path, 'rb').read(); p = d.index(b'\n') + 1 + 4 + 1 + 4
        n = U(d, p); p += 8
        for _ in range(3): p += 1 + d[p]
        nt = struct.unpack_from('<H', d, p)[0]; p += 2; types = []
        for _ in range(nt): l = U(d, p); types.append(d[p + 4:p + 4 + l].decode()); p += 4 + l
        s.type = [types[i & 0x7fff] for i in struct.unpack_from(f'<{n}H', d, p)]; p += 2 * n
        sizes = struct.unpack_from(f'<{n}I', d, p); p += 4 * n
        ns = U(d, p); p += 8; s.str = []
        for _ in range(ns): l = U(d, p); s.str.append(d[p + 4:p + 4 + l].decode('latin1')); p += 4 + l
        p += 4 + 4 * U(d, p); s.b = []
        for z in sizes: s.b.append(d[p:p + z]); p += z
    def net(s, i):  # name, controller, offset behind NiObjectNET
        b = s.b[i]; x = 4 * (s.type[i] == 'BSLightingShaderProperty')  # its shader type stands before the name
        o = x + 8 + 4 * U(b, x + 4); k = I(b, x)
        return (s.str[k] if k >= 0 else ''), I(b, o), o + 4
    def shapes(s):
        r = {}
        for i, t in enumerate(s.type):
            if t not in ('BSTriShape', 'BSSubIndexTriShape', 'BSDynamicTriShape'): continue
            name, _, o = s.net(i); b = s.b[i]; o += 4 + 12 + 36 + 4 + 4 + 16
            skin, sh, al, desc, _, nv = struct.unpack_from('<iiiQHH', b, o)
            r[name] = dict(id=i, skin=skin, sh=sh, al=al, desc=desc, nv=nv)
        return r
def rec(n, h):  # raw vertex records, offsets, bone names, partition block, positions of the triangles' start
    sk = n.b[h['skin']]; pi = I(sk, 4); p = n.b[pi]; bones = [n.net(k)[0] for k in struct.unpack_from(f'<{U(sk, 12)}i', sk, 16)]
    size, desc = U(p, 8), struct.unpack_from('<Q', p, 12)[0]; nv = U(p, 4) // size
    return np.frombuffer(p, np.uint8, nv * size, 20).reshape(nv, size), (lambda k: (desc >> 4 * k & 15) * 4), bones, pi, size, desc
def share(raw, off, bones, name):  # each vertex' weight on that bone
    if name not in bones: return np.zeros(len(raw))
    o = off(7); w = raw[:, o:o + 8].copy().view('<f2').astype(float); x = raw[:, o + 8:o + 12]
    return (w * (x == bones.index(name))).sum(1)
def patch_nif(src, dst, bone):
    a, b = Nif(src), Nif(dst); A, B = a.shapes(), b.shapes(); data = bytearray(open(dst, 'rb').read()); done = {}
    p = data.index(b'\n') + 1 + 9; n = U(data, p); p += 8
    for _ in range(3): p += 1 + data[p]
    nt = struct.unpack_from('<H', data, p)[0]; p += 2
    for _ in range(nt): p += 4 + U(data, p)
    p += 2 * n; sizes = struct.unpack_from(f'<{n}I', data, p); p += 4 * n; ns = U(data, p); p += 8
    for _ in range(ns): p += 4 + U(data, p)
    p += 4 + 4 * U(data, p); pos = [p + sum(sizes[:k]) for k in range(n)]
    for name, h in A.items():
        if h['skin'] < 0: continue
        ra, oa, ba, _, za, da = rec(a, h); i = np.flatnonzero(share(ra, oa, ba, bone) > 0)
        if not len(i): continue
        assert (share(ra, oa, ba, bone)[i] > .999).all(), f'{name}: points shared with another bone'
        rb, ob, bb, pi, zb, db = rec(b, B[name]); assert za == zb and da == db and len(ra) == len(rb), name
        assert (share(rb, ob, bb, bone)[i] > .998).all(), f'{name}: weights changed'
        assert bytes(data[pos[pi]:pos[pi] + len(b.b[pi])]) == b.b[pi]
        keep = np.ones(za, bool); keep[oa(7):oa(7) + 12] = False; new = rb.copy(); new[np.ix_(i, np.flatnonzero(keep))] = ra[np.ix_(i, np.flatnonzero(keep))]
        data[pos[pi] + 20:pos[pi] + 20 + new.size] = new.tobytes(); done[name] = set(i.tolist())
    open(dst + '.tmp', 'wb').write(data); os.replace(dst + '.tmp', dst); return done
def patch_tri(path, sun):
    d = open(path, 'rb').read(); assert d[:4] == b'PIRT'; o = 6; shapes = []
    for _ in range(struct.unpack_from('<H', d, 4)[0]):
        l = d[o]; name = d[o:o + 1 + l]; o += 1 + l; c = struct.unpack_from('<H', d, o)[0]; o += 2; ms = []; off = np.array(sorted(sun.get(name[1:].decode(), ())))
        for _ in range(c):
            l = d[o]; head = d[o:o + 5 + l]; o += 5 + l; k = struct.unpack_from('<H', d, o)[0]; o += 2
            r = np.frombuffer(d, np.dtype([('i', '<u2'), ('d', '<i2', 3)]), k, o); o += 8 * k; r = r[~np.isin(r['i'], off)]
            if len(r): ms.append(head + struct.pack('<H', len(r)) + r.tobytes())
        if ms: shapes.append(name + struct.pack('<H', len(ms)) + b''.join(ms))
    rest = d[o:]; open(path + '.tmp', 'wb').write(d[:4] + struct.pack('<H', len(shapes)) + b''.join(shapes) + rest); os.replace(path + '.tmp', path); return len(rest)
for s, bone in SUN.items():
    sun = []
    for w in '01':
        f = sorted(glob.glob(f'{glob.escape(out)}\\meshes\\!UBEGen\\isekai\\armor\\{s}\\cuirassf.*_{w}.nif'))[-1]
        sun.append(patch_nif(f'{src}\\meshes\\isekai\\armor\\{s}\\cuirassf_{w}.nif', f, bone))
    assert sun[0] == sun[1]; print(s, {k: len(v) for k, v in sun[0].items()}, 'bytes behind the tri data', patch_tri(f[:-6] + '.tri', sun[0]))
