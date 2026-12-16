#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Check the boot catalog and compare the EFI partition with the ISO tree."""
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


def check(iso, directory, native):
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

    def compare(name):
        data = subprocess.check_output(["mcopy", "-i", fat, "::/" + name, "-"])
        target = directory / "readback"
        subprocess.run(base + ["-extract", "/" + name, target], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not data or data != target.read_bytes():
            raise ValueError(f"EFI and ISO copies differ for {name}")
        target.unlink()
        return data

    loader = compare("EFI/BOOT/BOOTX64.EFI")
    if b"AROS EFI: direct x64 entry" not in loader:
        raise ValueError("Unexpected EFI loader")
    config = compare("aros.cfg").decode("ascii")
    modules = set(re.findall(r"^(?:kernel|module) +(.+)$", config, re.M))
    if not modules:
        raise ValueError("Empty boot configuration")
    for path in sorted(modules):
        compare(path)
    mode = "UEFI-only" if native else "BIOS and UEFI"
    print(f"{mode} catalog, loader, configuration and {len(modules)} boot files PASS")


if __name__ == "__main__":
    native = sys.argv[1:2] == ["--uefi-only"]
    if len(sys.argv) != (3 if native else 2):
        sys.exit("Usage: check-iso.py [--uefi-only] IMAGE.iso")
    try:
        with tempfile.TemporaryDirectory() as temp:
            check(sys.argv[-1], Path(temp), native)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"ISO check failed: {error}")
