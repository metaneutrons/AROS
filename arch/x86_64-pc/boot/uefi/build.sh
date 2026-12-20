#!/bin/sh
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
# Run in a new output directory. Arguments are absolute paths.
set -eu
src=$(cd "$(dirname "$0")" && pwd)
gen=${1:?pass the AROS SMP gen directory}
iso=${2:?pass the matching SMP ISO}
sh "$src/build-loader.sh" "$gen" "${3:-}"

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
    -rm_r /boot/grub /boot/pc-smp/bootstrap.xz /efi.img /efi /mach_kernel /System/Library/CoreServices/boot.efi \
    /Extras /Developer /C/Install-grub /C/Install-grub2 -- \
    -map startup /S/User-Startup -commit -end
