#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Check the boot catalog and compare the EFI partition with the ISO tree."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def check_native(iso, base, fat, report):
    # The USB firmware must see the same ESP as the CD firmware.
    esp = re.search(r"GPT start and size\s*:\s*2\s+(\d+)\s+(\d+)", report)
    if not esp or int(esp[2]) * 512 != fat.stat().st_size:
        raise ValueError("Missing or incorrectly sized GPT EFI partition")
    with Path(iso).open("rb") as stream:
        if any(stream.read(440)):
            raise ValueError("Unexpected MBR boot code")
        stream.seek(int(esp[1]) * 512)
        if stream.read(fat.stat().st_size) != fat.read_bytes():
            raise ValueError("GPT partition differs from the El Torito image")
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
        base + ["-report_el_torito", "plain", "-report_system_area", "plain",
                "-extract", "/efi.img", fat],
        check=True, capture_output=True, text=True,
    )
    entries = dict(re.findall(r"El Torito boot img\s*:\s*(\d+)\s+(BIOS|UEFI)\s+y\b",
                              result.stdout))
    paths = dict(re.findall(r"El Torito img path\s*:\s*(\d+)\s+(\S+)", result.stdout))
    expected = {"UEFI": "/efi.img"}
    if not native:
        expected["BIOS"] = "/boot/grub/i386-pc/grub2_eltorito"
    count = result.stdout.count("El Torito boot img")
    if count != len(expected) or {fw: paths.get(i) for i, fw in entries.items()} != expected:
        raise ValueError(f"Unexpected boot catalog, expected {expected}")
    if native:
        check_native(iso, base, fat, result.stdout)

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
