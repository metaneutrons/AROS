#!/usr/bin/env python3
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
"""Exercise the x64 EFI entry and its error paths using disposable OVMF variables."""
from pathlib import Path
import lzma
import re
import shutil
import subprocess
import sys
import tempfile
import time


XZ_ERRORS = ("crc", "short-xz", "trailing", "oversize", "unchecked")


KEYS = {
    "edit": ["down", "e", "spc", "x", "y", "left", "backspace", "z", "end",
             "backspace", "ret"],
    "cancel": ["up", "e", "spc", "x", "esc", "down", "ret"],
}


def keyboard(guest, case):
    for key in KEYS[case]:
        guest.stdin.write(f"sendkey {key} 40\n".encode())
        guest.stdin.flush()
        time.sleep(0.15)


CONFIG_ERRORS = {
    "bad-default": (b"default 2\nentry A\nkernel k", "default out of range"),
    "empty-entry": (b"entry A\nkernel k\nentry B", "missing kernel"),
    "duplicate": (b"kernel kernel\nkernel other", "duplicate kernel"),
    "bad-path": (b"kernel ../kernel", "invalid boot path"),
    "large-config": (b"#" * 8193, "file too large"),
    "unknown": (b"kernel kernel\nmodules aros-base.pkg", "unknown directive"),
}


def custom_config(esp):
    # Move the kernel and split the first member out of the USB package.
    # This boot needs both an individual ELF module and a renamed package.
    folder = esp / "boot"
    folder.mkdir()
    (esp / "kernel.xz").rename(folder / "smp.xz")
    package = esp / "poseidon.pkg.xz"
    data = lzma.decompress(package.read_bytes())
    package.unlink()
    pos = 13 + int.from_bytes(data[8:12], "big")
    start = pos + 4
    end = start + int.from_bytes(data[pos:start], "big")
    (folder / "keyboard.elf").write_bytes(data[start:end])
    rest = data[:4] + (len(data) - end + 8).to_bytes(4, "big") + data[end:]
    (folder / "usb.pkg.xz").write_bytes(lzma.compress(rest, check=lzma.CHECK_CRC32))
    lines = [
        "  # custom test", "", "kernel  boot/smp.xz", "module aros-bsp.pkg",
        "module aros-acpi.pkg", "module aros-base.pkg", "module aros-fs.pkg",
        "module boot/keyboard.elf", "module boot/usb.pkg",
        "args\tATA=32bit debug=serial efitest=custom  ",
    ]
    (esp / "aros.cfg").write_bytes("\r\n".join(lines).encode("ascii"))


def prepare(esp, case, failure):
    shutil.copytree("esp", esp, copy_function=shutil.copyfile)
    if case in ("second", "immediate"):
        path = esp / "aros.cfg"
        text = path.read_text().replace("default 1", "default 2")
        if case == "immediate":
            text = text.replace("timeout 3", "timeout 0")
        path.write_text(text)
        return
    if case == "custom":
        custom_config(esp)
        return
    if case == "fallback":
        (esp / "aros.cfg").unlink()
        return
    if case in CONFIG_ERRORS:
        (esp / "aros.cfg").write_bytes(CONFIG_ERRORS[case][0])
        return
    if case == "raw":
        for path in esp.glob("*.xz"):
            path.with_suffix("").write_bytes(lzma.decompress(path.read_bytes()))
            path.unlink()
        return
    path = esp / (failure + ".xz")
    data = path.read_bytes()
    if case == "missing":
        path.unlink()
    elif case == "crc":
        # Keep a valid raw copy to catch an incorrect fallback on corruption.
        path.with_suffix("").write_bytes(lzma.decompress(data))
        index_size = (int.from_bytes(data[-8:-4], "little") + 1) * 4
        damaged = bytearray(data)
        damaged[-12 - index_size - 1] ^= 1
        path.write_bytes(damaged)
    elif case == "short-xz":
        path.write_bytes(data[:-1])
    elif case == "trailing":
        path.write_bytes(data + data)
    else:
        payload = lzma.decompress(data)
        check = lzma.CHECK_CRC32
        if case == "truncated":
            payload = payload[:-1]
            payload = payload[:4] + len(payload).to_bytes(4, "big") + payload[8:]
        elif case == "oversize":
            payload = bytes((16 << 20) + 1)
        elif case == "unchecked":
            check = lzma.CHECK_NONE
        elif case == "malformed":
            payload = b"Not an ELF image"
        else:
            raise ValueError(case)
        path.write_bytes(lzma.compress(payload, check=check))


def boot(case, code, template, ram, failure=None, iso=None):
    log = Path(case + ".serial")
    log.write_text("")
    with tempfile.TemporaryDirectory(dir=".") as scratch:
        temp = Path(scratch)
        variables = temp / "vars.fd"
        shutil.copyfile(template, variables)
        esp = Path("esp")
        if failure or case in ("raw", "custom", "fallback", "second", "immediate"):
            esp = temp / "esp"
            prepare(esp, case, failure)
        args = [
            "qemu-system-x86_64", "-machine", "pc", "-cpu", "qemu64",
            "-accel", "tcg,thread=multi", "-m", str(ram), "-smp", "4",
            "-display", "none", "-nic", "none", "-monitor", "stdio", "-no-reboot",
            "-serial", f"file:{log}",
        ]
        bios = case.endswith("-bios")
        if not bios:
            args += [
                "-drive", f"if=pflash,format=raw,readonly=on,file={code}",
                "-drive", f"if=pflash,format=raw,file={variables}",
            ]
        if case.startswith(("usb-", "xhci-")):
            controller = "qemu-xhci" if case.startswith("xhci-") else "usb-ehci"
            args += [
                "-device", f"{controller},id=usb",
                "-drive", f"if=none,id=stick,format=raw,snapshot=on,file={iso}",
                "-device", "usb-storage,bus=usb.0,drive=stick,removable=on,bootindex=1",
            ]
        elif iso:
            args += ["-cdrom", iso, "-boot", "d"]
        else:
            args += [
                "-drive", f"if=ide,index=0,format=raw,snapshot=on,file=fat:ro:{esp}",
                "-cdrom", "system.iso", "-boot", "c",
            ]
        stop = "AROS EFI: load failed" if failure else "Workbench "
        sent = False
        with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL) as guest:
            try:
                timeout = 240 if case.startswith(("usb-", "xhci-")) else 90
                deadline = time.monotonic() + timeout
                while guest.poll() is None and time.monotonic() < deadline:
                    text = log.read_text(errors="replace")
                    if case in KEYS and not sent and "AROS EFI: menu ready" in text:
                        keyboard(guest, case)
                        sent = True
                    if stop in text or "SYSTEM PANIC" in text or "System halted." in text:
                        break
                    time.sleep(0.25)
            finally:
                guest.terminate()
                try:
                    guest.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    guest.kill()
        text = log.read_text(errors="replace")
        if "SYSTEM PANIC" in text or "System halted." in text:
            raise RuntimeError(f"{case}: guest halted, see {log}")
        if iso and "AROS-ISO-SHELL-OK" not in text:
            raise RuntimeError(f"{case}: no system startup marker, see {log}")
        if bios:
            if "AROS EFI x64" in text:
                raise RuntimeError("Unexpected EFI boot via BIOS")
            markers = ["AROS64", "4 usable", "AROS-ISO-SHELL-OK",
                       "Loader           GRUB", "Kickstart ", "Workbench "]
        else:
            if "Multiboot2" in text or "[bootstrap:" in text:
                raise RuntimeError(f"{case}: unexpected boot path, see {log}")
            markers = ["AROS EFI x64"]
        if failure:
            markers += [failure, stop]
            if case in CONFIG_ERRORS:
                markers.append("aros.cfg: " + CONFIG_ERRORS[case][1])
                if "XZ ready" in text or "built-in configuration" in text:
                    raise RuntimeError(f"{case}: invalid configuration used")
            if ("AROS EFI: invalid XZ" in text) != (case in XZ_ERRORS):
                raise RuntimeError(f"{case}: failure at wrong stage")
            if "direct x64 entry" in text:
                raise RuntimeError(f"{case}: unexpected handoff")
        elif not bios:
            if text.count("XZ ready") != (0 if case == "raw" else 6):
                raise RuntimeError(f"{case}: unexpected XZ count")
            if ("built-in configuration" in text) != (case == "fallback"):
                raise RuntimeError(f"{case}: wrong configuration source")
            expected = "ATA=32bit debug=serial"
            if case in ("edit", "second", "immediate"):
                expected += " nomonitors"
            if case == "edit":
                expected += " z"
            if case in KEYS:
                if "AROS EFI: timeout" in text:
                    raise RuntimeError(f"{case}: countdown still active")
                markers.append("AROS EFI: editor")
            if case == "cancel":
                markers.append("AROS EFI: edit cancelled")
            if case in ("immediate", "custom"):
                if "AROS EFI: menu ready" in text:
                    raise RuntimeError(f"{case}: menu should be hidden")
            elif case not in KEYS:
                markers += ["AROS EFI: menu ready", "AROS EFI: timeout"]
            if case == "custom":
                markers += ["boot/smp.xz", "boot/keyboard.elf", "boot/usb.pkg"]
                expected += " efitest=custom"
            if not re.search(r"Arguments +" + re.escape(expected) + r"$", text, re.M):
                raise RuntimeError(f"{case}: kernel arguments differ, see {log}")
            markers += ["[BOOT]", "Loader           AROS EFI", "GOP ready", "direct x64 entry",
                        "AROS64", "ACPI:", "4 usable",
                        "AROS-ISO-SHELL-OK" if iso else "AROS-EFI-SHELL-OK",
                        "Kickstart ", "Workbench "]
        for marker in markers:
            if marker not in text:
                raise RuntimeError(f"{case}: missing {marker}, see {log}")
        print(case, "PASS", flush=True)


if __name__ == "__main__":
    if len(sys.argv) == 5 and sys.argv[1] == "--uefi-only":
        iso, code, template = sys.argv[2:]
        for medium in ("iso", "usb", "xhci"):
            boot(f"{medium}-efi", code, template, 512, iso=iso)
        sys.exit(0)
    if len(sys.argv) == 5 and sys.argv[1] in ("--iso", "--usb", "--xhci"):
        iso, code, template = sys.argv[2:]
        medium = sys.argv[1][2:]
        for case in (f"{medium}-efi", f"{medium}-bios"):
            boot(case, code, template, 512, iso=iso)
        sys.exit(0)
    code, template = sys.argv[1:]
    if Path("esp/bootstrap").exists():
        raise RuntimeError("unexpected legacy bootstrap")
    for case in (*KEYS, "second", "immediate"):
        boot(case, code, template, 256)
    boot("custom", code, template, 256)
    boot("fallback", code, template, 256)
    for case in CONFIG_ERRORS:
        boot(case, code, template, 256, "aros.cfg")
    for case in XZ_ERRORS:
        boot(case, code, template, 256, "kernel")
    boot("raw", code, template, 256)
    boot("truncated", code, template, 512, "aros-base.pkg")
    boot("missing", code, template, 512, "aros-fs.pkg")
    boot("malformed", code, template, 512, "kernel")
    for ram in (512, 256):
        boot(f"boot-{ram}", code, template, ram)
