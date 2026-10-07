"""Extracts scripts\\source\\* from a Skyrim SE BSA (version 105, LZ4 frames) into a folder.

Usage: python tools/extract_bsa.py <bsa> <outdir>
Own minimal LZ4 frame/block decoder (the lz4 module is not a dependency). Format: UESP
"Skyrim Mod:Archive File Format". Used only to read RaceMenu's Papyrus sources for compiling.
"""
import os
import struct
import sys

PREFIX = "scripts\\source\\"


def lz4_block(src: bytes, pos: int, end: int, out: bytearray, limit: int) -> None:
    while pos < end:
        token = src[pos]
        pos += 1
        n = token >> 4
        if n == 15:
            while True:
                b = src[pos]
                pos += 1
                n += b
                if b != 255:
                    break
        if pos + n > end or len(out) + n > limit:
            raise ValueError("LZ4 literal run overshoots")
        out += src[pos:pos + n]
        pos += n
        if pos >= end:
            break  # last sequence has literals only
        offset = src[pos] | (src[pos + 1] << 8)
        pos += 2
        m = token & 15
        if m == 15:
            while True:
                b = src[pos]
                pos += 1
                m += b
                if b != 255:
                    break
        m += 4
        if offset == 0 or offset > len(out):
            raise ValueError("bad LZ4 offset")
        if len(out) + m > limit:
            raise ValueError("LZ4 match overshoots")
        start = len(out) - offset
        for i in range(m):  # byte-wise: matches may overlap their own output
            out.append(out[start + i])


def lz4_frame(src: bytes, limit: int) -> bytes:
    if struct.unpack_from("<I", src, 0)[0] != 0x184D2204:
        raise ValueError("not an LZ4 frame")
    flg, bd = src[4], src[5]
    block_checksum = flg & 0x10
    content_size = flg & 0x08
    content_checksum = flg & 0x04
    pos = 6 + (8 if content_size else 0) + 1  # FLG, BD, [size], header checksum
    out = bytearray()
    while True:
        (bsize,) = struct.unpack_from("<I", src, pos)
        pos += 4
        if bsize == 0:
            break
        raw = bsize & 0x80000000
        bsize &= 0x7FFFFFFF
        if pos + bsize > len(src) or len(out) + (bsize if raw else 0) > limit:
            raise ValueError("LZ4 block overshoots")
        if raw:
            out += src[pos:pos + bsize]
        else:
            lz4_block(src, pos, pos + bsize, out, limit)
        pos += bsize + (4 if block_checksum else 0)
    del content_checksum
    return bytes(out)


def extract(bsa: str, outdir: str) -> int:
    with open(bsa, "rb") as f:
        data = f.read()
    magic, version, folder_off, flags, nfolders, nfiles, _, _, _, _ = struct.unpack_from("<4sIIIIIIIHH", data, 0)
    if magic != b"BSA\0" or version != 105:
        raise ValueError(f"unsupported archive (magic {magic!r}, version {version})")
    default_compressed = bool(flags & 0x4)
    embed_names = bool(flags & 0x100)
    # folder records: hash u64, count u32, pad u32, offset u32, pad u32 (v105: 24 bytes)
    folders = [struct.unpack_from("<QIIII", data, folder_off + 24 * i)[1] for i in range(nfolders)]
    pos = folder_off + 24 * nfolders
    entries = []  # (folder name, size, offset)
    for count in folders:
        n = data[pos]
        name = data[pos + 1:pos + n].decode("ascii", "replace")  # n includes the terminating zero
        pos += 1 + n
        for _ in range(count):
            _, size, off = struct.unpack_from("<QII", data, pos)
            pos += 16
            entries.append((name, size, off))
    names = []
    for _ in range(nfiles):  # file name block
        end = data.index(b"\0", pos)
        names.append(data[pos:end].decode("ascii", "replace"))
        pos = end + 1
    written = 0
    for (folder, size, off), fname in zip(entries, names):
        path = (folder.replace("/", "\\") + "\\" + fname).lower()
        if not path.startswith(PREFIX):
            continue
        compressed = default_compressed != bool(size & 0x40000000)
        size &= 0x3FFFFFFF
        chunk = data[off:off + size]
        if len(chunk) != size:
            raise ValueError(f"{path}: file data beyond end of archive")
        if embed_names:
            chunk = chunk[1 + chunk[0]:]
        if compressed:
            (orig,) = struct.unpack_from("<I", chunk, 0)
            chunk = lz4_frame(chunk[4:], orig)
            if len(chunk) != orig:
                raise ValueError(f"{path}: size {len(chunk)} != {orig}")
        dest = os.path.join(outdir, path[len(PREFIX):])
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as out:
            out.write(chunk)
        written += 1
    return written


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    outdir = sys.argv[2]
    count = extract(sys.argv[1], outdir)
    base = os.path.join(outdir, "RaceMenuBase.psc")
    first = ""
    if os.path.exists(base):
        with open(base, "rb") as f:
            first = f.readline().decode("latin-1").strip().lower()
    if not first.startswith("scriptname racemenubase extends quest"):
        sys.exit(f"RaceMenuBase.psc missing or wrong first line: {first!r}")
    print(f"extracted {count} files to {outdir}")
