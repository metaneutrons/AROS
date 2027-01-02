/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#ifndef IA_DISKIO_H
#define IA_DISKIO_H

extern void AddSkipListEntry(struct List *SkipList, char *SkipEntry);
extern void ClearSkipList(struct List *SkipList);
extern BPTR RecursiveCreateDir(CONST_STRPTR dirpath);
extern LONG CopyDirArray(Class * CLASS, Object * self, CONST_STRPTR sourcePath,
    CONST_STRPTR destinationPath, CONST_STRPTR directories[], struct List *SkipList);
extern BOOL GetPartitionLimit(CONST_STRPTR devname, UQUAD *sizeMB, ULONG *maxMB,
    CONST_STRPTR *fsname, ULONG *formatType);
extern BOOL FormatPartition(CONST_STRPTR device, CONST_STRPTR name);

#endif /* IA_DISKIO_H */
