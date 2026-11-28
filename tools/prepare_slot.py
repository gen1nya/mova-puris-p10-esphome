"""Prepare one ESP-IDF OTA selector sector offline for an initial installation."""
import argparse
import hashlib
import struct
import zlib
from pathlib import Path

SECTOR = 4096
# name, type, subtype, address, size on the supported 4 MiB module
LAYOUT = [
    ("nvs", 1, 2, 0x9000, 0x4000),
    ("otadata", 1, 0, 0xD000, 0x2000),
    ("phy_init", 1, 1, 0xF000, 0x1000),
    ("ota_0", 0, 0x10, 0x10000, 0x1F0000),
    ("ota_1", 0, 0x11, 0x200000, 0x1F0000),
    ("storage", 1, 0xFF, 0x3F0000, 0x1000),
]


def prepare(table: bytes, selectors: bytes) -> bytes:
    if len(table) != SECTOR or len(selectors) != 2 * SECTOR:
        raise ValueError("Partition table or OTA selector read is incomplete.")
    for i, (name, kind, subtype, address, size) in enumerate(LAYOUT):
        magic, t, st, offset, length, label, flags = struct.unpack_from("<HBBII16sI", table, 32 * i)
        if (magic, t, st, offset, length, label.rstrip(b"\0"), flags) != (
            0x50AA, kind, subtype, address, size, name.encode(), 0
        ):
            raise ValueError("The device partition layout differs from the tested layout.")
    end = 32 * len(LAYOUT)
    if (table[end:end+16] != b"\xeb\xeb" + b"\xff"*14
            or table[end+16:end+32] != hashlib.md5(table[:end]).digest()
            or table[end+32:] != b"\xff"*(SECTOR-end-32)):
        raise ValueError("Unexpected entries or invalid partition table checksum.")

    # The install guide writes ota_1 and the second selector sector at fixed addresses.
    # Require the original, confirmed ota_0 selection and an unused second selector.
    seq, state, crc = struct.unpack_from("<I20xII", selectors)
    if (seq != 1 or state not in (2, 0xFFFFFFFF)
            or crc != zlib.crc32(selectors[:4], 0xFFFFFFFF)
            or selectors[SECTOR:] != b"\xff"*SECTOR):
        raise ValueError("Unexpected current boot selection. Stop before writing flash.")
    out = bytearray(b"\xff"*SECTOR)
    struct.pack_into("<I", out, 0, 2)
    struct.pack_into("<I", out, 28, zlib.crc32(out[:4], 0xFFFFFFFF))
    return bytes(out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backup_directory", type=Path)
    base = parser.parse_args().backup_directory
    try:
        sector = prepare((base / "partitions.bin").read_bytes(), (base / "otadata.bin").read_bytes())
        with (base / "select-ota1.bin").open("xb") as target:
            target.write(sector)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print("Partition layout and active ota_0 verified. Prepared selector for ota_1.")
