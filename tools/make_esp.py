"""Writes UBESlider.esp: one start-game-enabled quest carrying the UBESlider_RaceMenu script.

Record layout per UESP (Skyrim mod file format: TES4, GRUP, QUST, VMAD).
"""
import struct
import sys

FORM_VERSION = 44
# Own records carry the master count as high byte: one master (Skyrim.esm) -> own index 1.
QUEST_FORM_ID = 0x01000800


def sub(tag: bytes, data: bytes) -> bytes:
    return tag + struct.pack("<H", len(data)) + data


def zstr(s: str) -> bytes:
    return s.encode("ascii") + b"\0"


def record(tag: bytes, flags: int, form_id: int, data: bytes) -> bytes:
    return tag + struct.pack("<IIIIHH", len(data), flags, form_id, 0, FORM_VERSION, 0) + data


def group(label: bytes, records: bytes) -> bytes:
    return b"GRUP" + struct.pack("<I4sIIHH", 24 + len(records), label, 0, 0, FORM_VERSION, 0) + records


def vmad(script: str) -> bytes:
    name = script.encode("ascii")
    # version 5, object format 2, one script, no properties
    scripts = struct.pack("<hhH", 5, 2, 1) + struct.pack("<H", len(name)) + name + struct.pack("<BH", 0, 0)
    # QUST fragment section (UESP): unknown int8 = 2, fragment count 0, empty file name, alias count 0
    return scripts + struct.pack("<bHHH", 2, 0, 0, 0)


def build() -> bytes:
    # version, number of records and groups after TES4 (quest + its group), next object id
    hedr = struct.pack("<fII", 1.71, 2, 0x801)
    tes4 = record(b"TES4", 0x200, 0, sub(b"HEDR", hedr) + sub(b"CNAM", zstr("dstNr"))
                  + sub(b"MAST", zstr("Skyrim.esm")) + sub(b"DATA", struct.pack("<Q", 0)))
    # DNAM: flags uint16 (0x0001 start game enabled), priority, unknown, unknown int32, quest type
    dnam = struct.pack("<HBBIi", 0x0001, 0, 0, 0, 0)
    qust = record(b"QUST", 0, QUEST_FORM_ID, sub(b"EDID", zstr("UBESlider_RaceMenuQuest"))
                  + sub(b"VMAD", vmad("UBESlider_RaceMenu"))
                  + sub(b"FULL", zstr("UBE Slider RaceMenu"))
                  + sub(b"DNAM", dnam)
                  + sub(b"NEXT", b""))
    return tes4 + group(b"QUST", qust)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "UBESlider.esp"
    with open(out, "wb") as f:
        f.write(build())
    print("wrote", out)
