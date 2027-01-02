#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Check the boot catalog and compare the EFI partition with the ISO tree."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def check_partitions(iso, report, fat):
    # Partition 1 names the ISO 9660 filesystem, partition 2 the EFI files.
    found = {int(n): (int(kind, 16), int(start), int(size)) for n, kind, start, size in re.findall(
        r"MBR partition\s*:\s*(\d+)\s+0x\w+\s+(0x\w+)\s+(\d+)\s+(\d+)", report)}
    if set(found) != {1, 2} or found[1][:2] != (0xCD, 64) or found[2][0] != 0xEF:
        raise ValueError(f"Unexpected partition table: {found}")
    # The USB firmware must see the same ESP as the CD firmware.
    image = re.search(r"El Torito boot img\s*:\s*\d+\s+UEFI\s+y\s+none\s+\S+\s+\S+\s+(\d+)\s+(\d+)",
                      report)
    if not image or (int(image[2]) * 4, int(image[1])) != found[2][1:]:
        raise ValueError("EFI partition differs from the El Torito image")
    with Path(iso).open("rb") as stream:
        stream.seek((64 + 16 * 4) * 512)
        if stream.read(6) != b"\x01CD001":
            raise ValueError("Missing volume descriptor in the ISO 9660 partition")
        # macOS finds the filesystem through the Apple partition map.
        stream.seek(0)
        if stream.read(4) != b"ER\x08\x00":
            raise ValueError("Missing Apple driver descriptor")
        stream.seek(2 * 2048)
        entry = stream.read(80)
        if entry[:2] != b"PM" or entry[8:12] != b"\0\0\0\x10" \
                or entry[48:].rstrip(b"\0") != b"CD_ROM_Mode_2_Form_1":
            raise ValueError("Unexpected Apple partition map")
        stream.seek(found[2][1] * 512)
        fat.write_bytes(stream.read(found[2][2] * 512))


def check_native(iso, base):
    with Path(iso).open("rb") as stream:
        # The first eight bytes hold the driver descriptor of the Apple map.
        stream.seek(8)
        if any(stream.read(432)):
            raise ValueError("Unexpected MBR boot code")
    paths = subprocess.check_output(
        base + ["-find", "/", "-exec", "echo"], stderr=subprocess.DEVNULL, text=True,
    )
    for path in paths.splitlines():
        name = path.strip("'").lower()
        if "grub" in name or (name.startswith("/boot/") and "/bootstrap" in name):
            raise ValueError(f"Unexpected legacy file: {path}")


def fat_file(image, path):
    return subprocess.check_output(["mcopy", "-i", image, "::/" + path, "-"])


def check_preserved(before, installed):
    def entries(image):
        listing = subprocess.check_output(
            ["mdir", "-i", image, "-b", "-/", "::/"], text=True)
        return {name[3:] for name in listing.splitlines() if name.startswith("::/")}

    original = entries(before)
    current = entries(installed)
    if not original or not original.issubset(current):
        raise ValueError("Empty reference or missing original ESP entries")
    for path in sorted(current - original):
        if path not in ("EFI/", "EFI/AROS/") and not path.startswith("EFI/AROS/"):
            raise ValueError(f"Unexpected addition to shared ESP: {path}")
    files = [path for path in original if not path.endswith("/")]
    for path in sorted(files):
        if fat_file(before, path) != fat_file(installed, path):
            raise ValueError(f"Existing ESP file changed: {path}")
    print(f"Preserved {len(files)} existing ESP files PASS")


def check(iso, directory, native, installed=None, before=None):
    base = ["xorriso", "-osirrox", "on", "-indev", iso]
    signature = directory / "AROS.boot"
    subprocess.run(base + ["-extract", "/AROS.boot", signature], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if b"x86_64" not in signature.read_bytes().splitlines():
        raise ValueError("Missing x86_64 boot signature")
    fat = directory / "efi.img"
    result = subprocess.run(
        base + ["-report_el_torito", "plain", "-report_system_area", "plain"],
        check=True, capture_output=True, text=True,
    )
    entries = dict(re.findall(r"El Torito boot img\s*:\s*(\d+)\s+(BIOS|UEFI)\s+y\b",
                              result.stdout))
    paths = dict(re.findall(r"El Torito img path\s*:\s*(\d+)\s+(\S+)", result.stdout))
    expected = {"UEFI": None}
    if not native:
        expected["BIOS"] = "/boot/grub/i386-pc/grub2_eltorito"
    count = result.stdout.count("El Torito boot img")
    if count != len(expected) or {fw: paths.get(i) for i, fw in entries.items()} != expected:
        raise ValueError(f"Unexpected boot catalog, expected {expected}")
    check_partitions(iso, result.stdout, fat)
    if native:
        check_native(iso, base)

    def iso_file(name):
        target = directory / "readback"
        subprocess.run(base + ["-extract", "/" + name, target], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        data = target.read_bytes()
        target.unlink()
        return data

    fallback = "EFI/BOOT/BOOTX64.EFI"
    if before:
        check_preserved(before, installed)
        vendor = "EFI/AROS/BOOTX64.EFI"
        binary = iso_file(vendor)
        if b"AROS EFI: shared ESP" not in binary or fat_file(installed, vendor) != binary:
            raise ValueError("Unexpected shared ESP loader")

    def compare(name):
        data = fat_file(fat, name)
        if not data or data != iso_file(name):
            raise ValueError(f"EFI and ISO copies differ for {name}")
        if installed and not (before and name == fallback):
            path = "EFI/AROS/" + name if before else name
            if fat_file(installed, path) != data:
                raise ValueError(f"Installed file differs from the ISO: {path}")
        return data

    loader = compare(fallback)
    if b"AROS EFI: direct x64 entry" not in loader:
        raise ValueError("Unexpected EFI loader")
    config = compare("aros.cfg").decode("ascii")
    modules = set(re.findall(r"^(?:kernel|module) +(.+)$", config, re.M))
    if not modules:
        raise ValueError("Empty boot configuration")
    for path in sorted(modules):
        compare(path)
    if installed:
        print(f"Installed EFI loader, configuration and {len(modules)} boot files PASS")
    mode = "UEFI-only" if native else "BIOS and UEFI"
    print(f"{mode} catalog, loader, configuration and {len(modules)} boot files PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--uefi-only", action="store_true")
    parser.add_argument("--installed", help="Installed FAT image or disk.raw@@byte_offset")
    parser.add_argument("--before", help="Original shared ESP, in the same format as --installed")
    parser.add_argument("iso")
    args = parser.parse_args()
    if args.before and not args.installed:
        parser.error("--before requires --installed")
    try:
        with tempfile.TemporaryDirectory() as temp:
            check(args.iso, Path(temp), args.uefi_only, args.installed, args.before)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"ISO check failed: {error}")
