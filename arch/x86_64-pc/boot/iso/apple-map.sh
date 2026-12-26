#!/bin/sh
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
# Add an Apple partition map to a live image that has an MBR.
#
# macOS mounts ISO 9660 from a partitioned image only if the partition has a
# CD sector type, which an MBR cannot name. The map uses 2048 byte blocks.
# xorriso leaves this part of the system area empty.
set -eu
image=$1

entry=$(mktemp "$image.map.XXXXXXXX")
trap 'rm -f "$entry"' EXIT
trap 'exit 1' HUP INT TERM

be32()
{
    printf '%b' "$(printf '\\0%03o\\0%03o\\0%03o\\0%03o' \
        $(($1 >> 24 & 255)) $(($1 >> 16 & 255)) \
        $(($1 >> 8 & 255)) $(($1 & 255)))"
}

# map block, partition name, type, first block, number of blocks
apm_entry()
{
    {
        printf 'PM\0\0'
        be32 2
        be32 "$4"
        be32 "$5"
        printf '%-32s%-32s' "$2" "$3" | tr ' ' '\0'
        be32 0
        be32 "$5"
        be32 3
    } > "$entry"
    dd if="$entry" of="$image" bs=2048 seek="$1" conv=notrunc \
        2>/dev/null
}

blocks=$(($(wc -c < "$image") / 2048))
apm_entry 1 Apple Apple_partition_map 1 2
apm_entry 2 AROS CD_ROM_Mode_2_Form_1 16 $((blocks - 16))

# Driver descriptor: signature and block size. The other four bytes continue
# the boot code of GRUB, if there is any. It leaves room at its start.
printf 'ER\010\0\353\002\377\377' > "$entry"
dd if="$entry" of="$image" bs=2048 conv=notrunc 2>/dev/null
