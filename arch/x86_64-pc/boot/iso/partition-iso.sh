#!/bin/sh
# Copyright (C) 2027, The AROS Development Team. All rights reserved.
# Give a GRUB rescue image a partition table that names its filesystems.
# Partition 1 (type 0xCD) holds the ISO 9660 filesystem, partition 2 (0xEF)
# the EFI boot files. The same image boots from optical media and disks, and
# macOS can open it.
set -eu
xorriso=$1
input=$2
output=$3
mbr=$4

work=$(mktemp -d "$output.tmp.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

# Optical media boot the EFI image from the ISO tree, disks from a partition.
"$xorriso" -osirrox on -indev "$input" -extract /efi.img "$work/efi.img"

# Sector 16 of the partition needs its own volume descriptors, so the
# filesystem starts at 16 * 2048 bytes and stays readable from sector 0.
# xorriso does not take the name trees of the input over, so ask for them.
"$xorriso" -indev "$input" -outdev "$work/live.iso" \
    -preparer_id "The AROS Dev Team (www.aros.org)" \
    -hfsplus off \
    -joliet on \
    -compliance iso_9660_1999:allow_dir_id_ext \
    -boot_image any discard \
    -boot_image any cat_path=/boot.catalog \
    -boot_image grub bin_path=/boot/grub/i386-pc/eltorito.img \
    -boot_image grub grub2_boot_info=on \
    -boot_image any boot_info_table=on \
    -boot_image any load_size=2048 \
    -boot_image grub grub2_mbr="$mbr" \
    -boot_image any next \
    -append_partition 2 0xef "$work/efi.img" \
    -boot_image any efi_path=/efi.img \
    -boot_image any platform_id=0xef \
    -boot_image any emul_type=no_emulation \
    -boot_image any partition_offset=16 \
    -boot_image any iso_mbr_part_type=0xcd \
    -boot_image any mbr_force_bootable=on

sh "$(dirname "$0")/apple-map.sh" "$work/live.iso"
mv -f "$work/live.iso" "$output"
