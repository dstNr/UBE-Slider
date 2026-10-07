"""Rewrite the build-identity header fields of a compiled Papyrus script (.pex).

The compiler stores the source path, the Windows user name and the machine name in the header.
This replaces the user and machine name with "builder" / "build" and the source path with its file name.
Fails closed: a malformed or truncated file exits non-zero and writes nothing.
Usage: scrub_pex.py <in.pex> <out.pex>
"""
import os
import struct
import sys


def main(src, dst):
    with open(src, "rb") as f:
        d = f.read()
    if d[:4] != bytes.fromhex("fa57c0de"):
        sys.exit("not a pex file: " + src)
    o = 4 + 2 + 2 + 8  # magic, version, game id, compile time
    fields = []
    for _ in range(3):  # source file, user name, machine name
        if o + 2 > len(d):
            sys.exit("truncated pex header: " + src)
        (n,) = struct.unpack(">H", d[o:o + 2])
        if o + 2 + n > len(d):
            sys.exit("truncated pex header: " + src)
        fields.append(d[o + 2:o + 2 + n])
        o += 2 + n
    source = fields[0].replace(b"/", b"\\").split(b"\\")[-1]
    new = [source, b"builder", b"build"]
    head = d[:16] + b"".join(struct.pack(">H", len(f)) + f for f in new)
    tmp = dst + ".tmp"
    try:
        with open(tmp, "wb") as f:
            f.write(head + d[o:])
        os.replace(tmp, dst)
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
