#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Compare virt-fw-vars JSON snapshots around an InstallAROS run."""
import argparse
import json
from pathlib import Path
import re
import struct
import sys
import uuid


def variables(path):
    result = {}
    for entry in json.loads(path.read_text())["variables"]:
        name = entry["name"]
        if entry["guid"].lower() != "8be4df61-93ca-11d2-aa0d-00e098032b8c":
            continue
        if re.fullmatch(r"Boot(Order|Next|[0-9A-F]{4})", name):
            if name in result:
                raise ValueError(f"Duplicate {name}")
            result[name] = (entry["attr"], bytes.fromhex(entry["data"]))
    return result


def expected(disk, number, shared):
    # The QEMU fixture uses 512-byte logical sectors.
    with disk.open("rb") as stream:
        stream.seek(512)
        header = stream.read(512)
        table, count, size = struct.unpack_from("<QII", header, 72)
        if header[:8] != b"EFI PART" or not 1 <= number <= count or size < 128:
            raise ValueError("Invalid GPT or partition number")
        stream.seek(512 * table + size * (number - 1))
        entry = stream.read(128)
    if uuid.UUID(bytes_le=entry[:16]) != uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b"):
        raise ValueError("Expected an EFI system partition")
    start, end = struct.unpack_from("<QQ", entry, 32)
    hd = struct.pack("<BBHIQQ16sBB", 4, 1, 42, number, start, end - start + 1,
                     entry[16:32], 2, 2)
    folder = "AROS" if shared else "BOOT"
    path = (f"\\EFI\\{folder}\\BOOTX64.EFI\0").encode("utf-16le")
    nodes = hd + struct.pack("<BBH", 4, 4, len(path) + 4) + path + bytes.fromhex("7fff0400")
    return struct.pack("<IH", 1, len(nodes)) + "AROS\0".encode("utf-16le") + nodes


def check(args):
    before, after = variables(args.before), variables(args.after)
    attrs, order = before.pop("BootOrder", (7, b""))
    flags, updated = after.pop("BootOrder")
    if attrs != flags or len(order) % 2 or updated[:-2] != order or len(updated) < 2:
        raise ValueError("BootOrder changed beyond one appended entry")
    for key, value in before.items():
        if after.get(key) != value:
            raise ValueError(f"Existing variable changed: {key}")
    number = int.from_bytes(updated[-2:], "little")
    key = f"Boot{number:04X}"
    if after.keys() - before.keys() != {key} or (number,) in struct.iter_unpack("<H", order):
        raise ValueError("Expected exactly one unused boot number")
    if after[key] != (7, expected(args.disk, args.partition, args.shared)):
        raise ValueError(f"Unexpected attributes, label or device path in {key}")
    print(f"PASS: preserved existing entries and appended {key} (AROS)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--shared", action="store_true")
    parser.add_argument("--partition", type=int, default=1)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("disk", type=Path)
    try:
        check(parser.parse_args())
    except (OSError, KeyError, ValueError, struct.error) as error:
        sys.exit(f"Boot variable check failed: {error}")
