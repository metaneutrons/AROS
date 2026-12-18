#ifndef PARTITION_HYBRIDISO_H
#define PARTITION_HYBRIDISO_H

/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Private probe shared by the boot and hotplug partition scanners.
    Only prefer the ISO view when the GPT and El Torito maps agree.
*/

#include <libraries/uuid.h>
#include <proto/partition.h>
#include <string.h>

#define ISO_BLOCK_BYTES 2048

static ULONG isoLE32(const UBYTE *p)
{
    return p[0] | ((ULONG)p[1] << 8) | ((ULONG)p[2] << 16) | ((ULONG)p[3] << 24);
}

static ULONG isoBoth32(const UBYTE *p)
{
    ULONG be = ((ULONG)p[4] << 24) | ((ULONG)p[5] << 16) | ((ULONG)p[6] << 8) | p[7];

    return isoLE32(p) == be ? be : 0;
}

/* The scanner owns the open root handle. Reuse its scratch buffer.
 * ReadPartitionDataQ returns the I/O status, not the transfer count. */
static BOOL isoRead(struct Library *PartitionBase, struct PartitionHandle *root,
    ULONG block, ULONG limit)
{
    if (block >= limit)
        return FALSE;
    if (ReadPartitionDataQ(root, root->buffer, ISO_BLOCK_BYTES, (UQUAD)block * 4))
        return FALSE;
    return root->bd->ioreq->iotd_Req.io_Actual == ISO_BLOCK_BYTES;
}

static BOOL isoBootEntry(const UBYTE *entry, UQUAD start, UQUAD sectors)
{
    ULONG count = entry[6] | (entry[7] << 8);

    /* El Torito permits partial loads. Only prefer the ISO when the
     * catalog describes the complete EFI partition unambiguously. */
    return entry[0] == 0x88 && entry[1] == 0 && count && count == sectors &&
        (UQUAD)isoLE32(entry + 8) * 4 == start;
}

/* Accept only catalogs whose EFI entry is in the first catalog block.
 * BIOS-first media carry it in a section after the default entry. */
static BOOL isoCatalog(const UBYTE *p, UQUAD start, UQUAD sectors)
{
    ULONG i, sum = 0;

    if (p[0] != 1 || p[30] != 0x55 || p[31] != 0xaa)
        return FALSE;
    for (i = 0; i < 32; i += 2)
        sum += p[i] | (p[i + 1] << 8);
    if (sum & 0xffff)
        return FALSE;
    if (p[1] == 0xef && isoBootEntry(p + 32, start, sectors))
        return TRUE;

    for (i = 64; i < ISO_BLOCK_BYTES; )
    {
        const UBYTE *section = p + i;
        ULONG count = section[2] | (section[3] << 8);

        if (section[0] != 0x90 && section[0] != 0x91)
            return FALSE;
        i += 32;
        if (!count || count > (ISO_BLOCK_BYTES - i) / 32)
            return FALSE;
        for (; count; count--, i += 32)
        {
            if (section[1] == 0xef && isoBootEntry(p + i, start, sectors))
                return TRUE;
        }
        if (section[0] == 0x91)
            break;
    }
    return FALSE;
}

static BOOL isoDescriptors(struct Library *PartitionBase, struct PartitionHandle *root,
    UQUAD start, UQUAD sectors, UQUAD last)
{
    const UBYTE *p = root->buffer;
    ULONG blocks, dir, bytes, i, catalog = 0;

    if (!isoRead(PartitionBase, root, 16, root->dg.dg_TotalSectors / 4))
        return FALSE;
    if (memcmp(p, "\001CD001\001", 7) || memcmp(p + 128, "\000\010\010\000", 4))
        return FALSE;
    blocks = isoBoth32(p + 80);
    dir = isoBoth32(p + 158);
    bytes = isoBoth32(p + 166);
    if (blocks > root->dg.dg_TotalSectors / 4 || last >= (UQUAD)blocks * 4 ||
        p[156] < 34 || p[157] || !(p[181] & 2) || dir < 18 || dir >= blocks ||
        !bytes || bytes > (UQUAD)(blocks - dir) * ISO_BLOCK_BYTES)
        return FALSE;

    /* Bound discovery even on a medium with no descriptor terminator. */
    for (i = 17; i < 48; i++)
    {
        if (!isoRead(PartitionBase, root, i, blocks) || memcmp(p + 1, "CD001", 5))
            return FALSE;
        if (p[0] == 255)
            break;
        if (!p[0] && !memcmp(p + 7, "EL TORITO SPECIFICATION", 23))
            catalog = isoLE32(p + 71);
    }
    if (i == 48 || dir <= i || catalog <= i || !isoRead(PartitionBase, root, dir, blocks))
        return FALSE;
    if (p[0] < 34 || p[1] || !(p[25] & 2) || p[32] != 1 || p[33] ||
        isoBoth32(p + 2) != dir || isoBoth32(p + 10) != bytes)
        return FALSE;
    return isoRead(PartitionBase, root, catalog, blocks) && isoCatalog(p, start, sectors);
}

/* Do not claim a disk with an incomplete partition map or spare space
 * beyond the image. GPT limits are inclusive, in 512-byte sectors. */
static BOOL isoMapEnd(struct Library *PartitionBase, struct PartitionHandle *root,
    UQUAD last, UQUAD *limit)
{
    UQUAD usable = 0;

    GetPartitionTableAttrsTags(root, PTT_LASTUSABLE, &usable, TAG_DONE);
    if (usable < last || usable - last >= ISO_BLOCK_BYTES / 512)
        return FALSE;
    *limit = usable;
    return TRUE;
}

static BOOL IsHybridISO(struct Library *PartitionBase, struct PartitionHandle *root)
{
    static const uuid_t basic = MAKE_UUID(0xebd0a0a2, 0xb9e5, 0x4433, 0x87c0, 0x68b6b72699c7ULL);
    static const uuid_t esp = MAKE_UUID(0xc12a7328, 0xf81f, 0x11d2, 0xba4b, 0x00a0c93ec93bULL);
    static const uuid_t hfs = MAKE_UUID(0x48465300, 0, 0x11aa, 0xaa11, 0x00306543ecacULL);
    struct PartitionHandle *part;
    UQUAD last = 63, start = 0, sectors = 0, limit;
    BOOL haveHFS = FALSE, haveTail = FALSE;

    if (root->root || root->table->type != PHPTT_GPT || root->dg.dg_SectorSize != 512)
        return FALSE;

    /* Require contiguous image ranges from the primary descriptor.
     * Leave unrelated partitions, unknown types and partial maps alone. */
    for (part = (struct PartitionHandle *)root->table->list.lh_Head;
         part->ln.ln_Succ; part = (struct PartitionHandle *)part->ln.ln_Succ)
    {
        struct PartitionType type = { 0 };
        UQUAD first = 0, end = 0;

        GetPartitionAttrsTags(part, PT_TYPE, &type, PT_STARTBLOCK, &first,
            PT_ENDBLOCK, &end, TAG_DONE);
        if (type.id_len != sizeof(uuid_t) || first != last + 1 || end < first ||
            end >= root->dg.dg_TotalSectors)
            return FALSE;
        /* Basic Data can also be a real FAT volume. Never hide it. */
        if (!memcmp(type.id, &basic, sizeof(basic)) && part->de.de_DosType)
            return FALSE;

        /* ISO data, EFI image, optional HFS image and data tail.
         * Do not suppress a further partition, even of a known type. */
        if (last == 63)
        {
            if (memcmp(type.id, &basic, sizeof(basic)))
                return FALSE;
        }
        else if (!start)
        {
            if (memcmp(type.id, &esp, sizeof(esp)))
                return FALSE;
            start = first;
            sectors = end - first + 1;
        }
        else if (haveTail)
            return FALSE;
        else if (!memcmp(type.id, &basic, sizeof(basic)))
            haveTail = TRUE;
        else if (!haveHFS && !memcmp(type.id, &hfs, sizeof(hfs)))
            haveHFS = TRUE;
        else
            return FALSE;
        last = end;
    }
    return start && isoMapEnd(PartitionBase, root, last, &limit) &&
        isoDescriptors(PartitionBase, root, start, sectors, limit);
}

#endif
