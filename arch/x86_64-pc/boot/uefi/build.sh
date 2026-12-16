#!/bin/sh
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
# Run in a new output directory. Arguments are absolute paths.
set -eu
src=$(cd "$(dirname "$0")" && pwd)
gen=${1:?pass the AROS SMP gen directory}
iso=${2:?pass the matching SMP ISO}
root="$src/../../../.."
# Use an exact XZ Embedded source revision, optionally from a local clone.
rev=52f2742ffcc8e19ad8fed94c03b8b16337b28bd0
repo=${3:-}
if [ -z "$repo" ]; then
    repo=xz-repo
    git init -q "$repo"
    git -C "$repo" fetch --depth=1 https://github.com/tukaani-project/xz-embedded.git "$rev"
fi
mkdir xz-src
git -C "$repo" archive "$rev" linux/lib/xz linux/include/linux/xz.h userspace/xz_config.h COPYING > xz-src.tar
tar -xf xz-src.tar -C xz-src
mkdir esp
mkdir -p esp/EFI/BOOT
cp "$src/aros.cfg" esp/aros.cfg
cp esp/aros.cfg default.bin
printf '\000' >> default.bin
xxd -i < default.bin > default.inc
compile() {
    clang -target x86_64-w64-mingw32 -include "$src/abi.h" -ffreestanding \
        -mno-red-zone -fno-stack-protector -Os -DELF_64BIT \
        -DXZ_DEC_SINGLE -I. -Ixz-src/userspace -Ixz-src/linux/include/linux \
        -I"$root/bootstrap/include" -isystem "$gen/include/aros/stdc" \
        -isystem "$gen/include" -c "$@"
}
compile -Wall -Wextra -Werror "$src/loader.c" "$src/config.c" "$src/menu.c" "$src/modules.c" "$src/decompress.c"
compile "$root/bootstrap/elfloader.c"
xz=xz-src/linux/lib/xz
compile "$xz/xz_crc32.c" "$xz/xz_dec_stream.c" "$xz/xz_dec_lzma2.c"
clang -target x86_64-pc-windows-msvc -c "$src/handoff.S"
lld-link /subsystem:efi_application /entry:efi_main /nodefaultlib \
    /out:esp/EFI/BOOT/BOOTX64.EFI loader.o config.o menu.o modules.o elfloader.o handoff.o \
    decompress.o xz_crc32.o xz_dec_stream.o xz_dec_lzma2.o

for module in pc-smp/kernel pc-smp/aros-bsp.pkg pc-smp/aros-acpi.pkg \
              aros-base.pkg aros-fs.pkg poseidon.pkg
do
    name=${module##*/}
    xorriso -osirrox on -indev "$iso" -extract "/boot/$module.xz" "esp/$name.xz"
done

# Data disc only. Keep the CD filesystem available to DOS without
# providing firmware with an alternate boot path.
printf 'Echo >DEBUG: "AROS-EFI-SHELL-OK"\nSYS:Tools/ShowConfig >DEBUG:\nVersion >DEBUG:\n' > startup
xorriso -indev "$iso" -outdev system.iso -boot_image any discard \
    -find / -wholename /boot/grub -or -wholename /boot/pc-smp/bootstrap.xz \
        -or -wholename /efi.img -or -wholename /efi -or -wholename /EFI -or -wholename /mach_kernel \
        -or -wholename /System/Library/CoreServices/boot.efi -or -wholename /Extras \
        -or -wholename /Developer -or -wholename /C/Install-grub \
        -or -wholename /C/Install-grub2 -exec rm_r -- \
    -map startup /S/User-Startup -commit -end
