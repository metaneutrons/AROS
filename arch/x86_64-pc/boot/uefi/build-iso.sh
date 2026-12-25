#!/bin/sh
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
# Package the configured PC tree with native EFI and optional BIOS boot images.
set -eu
src=$(cd "$(dirname "$0")" && pwd)
gen=$1
tree=$2
output=$3
xorriso=$4
bios=$5
repo=$6
shift 6

# DOS checks the architecture before it accepts a volume as SYS:.
# Firmware can start the kernel even when the system tree is incomplete.
if ! grep -Fxq x86_64 "$tree/AROS.boot"; then
    echo "Missing or incompatible x86_64 AROS.boot in $tree" >&2
    exit 1
fi

for tool in "${xorriso:?xorriso is required}" mformat mcopy; do
    command -v "$tool" >/dev/null || { echo "Missing ISO tool: $tool" >&2; exit 1; }
done

work=$(mktemp -d "$output.tmp.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
# Use the same ordered boot files as GRUB, including the architecture
# directory. The ISO and its embedded FAT volume share a configuration.
test "$#" -gt 0 || { echo "Empty PC module list" >&2; exit 1; }
printf '%s\n' "$@" > "$work/paths"
awk '
    NR == FNR {
        sub(/^\//, "")
        files[++count] = $0
        next
    }
    $1 == "kernel" {
        print "kernel", files[1]
        for (i = 2; i <= count; i++)
            print "module", files[i]
        next
    }
    $1 != "module" { print }
' "$work/paths" "$src/aros.cfg" > "$work/iso.cfg"
(cd "$work" && sh "$src/build-loader.sh" "$gen" "$repo" "$work/iso.cfg" install)

# El Torito stores the load size in 512-byte sectors. A 16 MiB ESP
# fits that field. Fail the build if the compressed files do not fit.
for module do
    mkdir -p "$work/esp${module%/*}"
    cp "$tree$module" "$work/esp$module"
done
fat=$work/efi.img
mformat -i "$fat" -C -T 32768 -v AROSBOOT ::
mcopy -s -i "$fat" "$work/esp/"* ::/

# Only the hybrid variant needs a BIOS entry and executable MBR.
# Exclude stale legacy files if a previous build used the same tree.
if [ -n "$bios" ]; then
    set -- --grub2-mbr "$tree/${bios%/*}/boot_hybrid.img" --mbr-force-bootable \
        -c boot.catalog -b "$bios" -no-emul-boot -boot-load-size 4 \
        -boot-info-table --grub2-boot-info -eltorito-alt-boot
else
    set -- -c boot.catalog -m "$tree/boot/grub" -m "$tree/boot/*/bootstrap*" \
        -m "$tree/C/Install-grub" -m "$tree/C/Install-grub2"
fi
# The MBR names both filesystems. Partition 1 is ISO 9660 with its own
# volume descriptors, partition 2 the FAT image of the UEFI boot entry.
"$xorriso" -as mkisofs -o "$work/live.iso" \
    -V "AROS Live CD" -publisher "The AROS Dev Team" \
    -p "The AROS Dev Team (www.aros.org)" -sysid AROS-x86_64-pc \
    -allow-leading-dots -iso-level 4 -l -J -r \
    -partition_offset 16 -iso_mbr_part_type 0xcd \
    -append_partition 2 0xef "$fat" \
    "$@" -e --interval:appended_partition_2:all:: -no-emul-boot \
    -m "$tree/efi" -m "$tree/EFI" -m "$tree/efi.img" \
    -graft-points "/=$tree" \
    "/EFI=$work/esp/EFI" "/aros.cfg=$work/esp/aros.cfg" \
    "/EFI/AROS/BOOTX64.EFI=$work/shared.efi"
sh "$src/../iso/apple-map.sh" "$work/live.iso"
mv -f "$work/live.iso" "$output"
