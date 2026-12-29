/* Copyright (C) 2026, The AROS Development Team. All rights reserved. */
#include "buffer.h"
#include "backend.h"

#ifdef RD_FILES_TEST
#include "files_test_platform.h"
#else
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#endif

#include <limits.h>
#include <string.h>

#define RD_FILE_ENUM_MAX 128u
#define RD_FILE_READ_CHUNK 4096u

struct rd_files
{
    BPTR root;
};

struct rd_walk
{
    BPTR previous;
    BPTR current;
    bool active;
};

static bool rd_is_link_type(LONG type)
{
    return type == ST_SOFTLINK || type == ST_LINKDIR || type == ST_LINKFILE;
}

static bool rd_is_directory_type(LONG type)
{
    return type == ST_ROOT || type == ST_USERDIR;
}

static bool rd_is_regular_type(LONG type)
{
    return type == ST_FILE;
}

static bool rd_field_length(const UBYTE *field, size_t capacity, size_t *length)
{
    size_t i;

    for (i = 0; i < capacity; ++i)
    {
        if (field[i] == '\0')
        {
            *length = i;
            return true;
        }
    }
    return false;
}

static bool rd_fields_equal(const UBYTE *a, const UBYTE *b, size_t capacity)
{
    size_t a_length, b_length;

    if (!rd_field_length(a, capacity, &a_length) ||
        !rd_field_length(b, capacity, &b_length) || a_length != b_length)
    {
        return false;
    }
    return memcmp(a, b, a_length) == 0;
}

static bool rd_fib_size_long(const struct FileInfoBlock *fib, uint32_t *size)
{
    uint64_t value = (uint64_t)fib->fib_Size;

    if (value > (uint64_t)INT32_MAX)
    {
        return false;
    }
    *size = (uint32_t)value;
    return true;
}

static bool rd_fib_equal(const struct FileInfoBlock *a, const struct FileInfoBlock *b)
{
    return a->fib_DirEntryType == b->fib_DirEntryType &&
           a->fib_Protection == b->fib_Protection &&
           a->fib_EntryType == b->fib_EntryType && a->fib_Size == b->fib_Size &&
           a->fib_NumBlocks == b->fib_NumBlocks &&
           a->fib_Date.ds_Days == b->fib_Date.ds_Days &&
           a->fib_Date.ds_Minute == b->fib_Date.ds_Minute &&
           a->fib_Date.ds_Tick == b->fib_Date.ds_Tick &&
           a->fib_OwnerUID == b->fib_OwnerUID && a->fib_OwnerGID == b->fib_OwnerGID &&
           rd_fields_equal(a->fib_FileName, b->fib_FileName, sizeof(a->fib_FileName)) &&
           rd_fields_equal(a->fib_Comment, b->fib_Comment, sizeof(a->fib_Comment));
}

static int rd_metadata_from_fib(const struct FileInfoBlock *fib,
                                struct rd_metadata *metadata)
{
    size_t name_length, comment_length;
    uint32_t size;

    if (!rd_fib_size_long(fib, &size))
    {
        return RD_LIMIT;
    }
    if (!rd_field_length(fib->fib_FileName, sizeof(fib->fib_FileName), &name_length) ||
        !rd_field_length(fib->fib_Comment, sizeof(fib->fib_Comment), &comment_length))
    {
        return RD_IO;
    }

    if (name_length >= sizeof(metadata->name) ||
        comment_length >= sizeof(metadata->comment))
    {
        return RD_LIMIT;
    }

    memset(metadata, 0, sizeof(*metadata));
    metadata->protection = (uint32_t)fib->fib_Protection;
    metadata->size = size;
    metadata->type = (int32_t)fib->fib_DirEntryType;
    metadata->days = (int32_t)fib->fib_Date.ds_Days;
    metadata->minutes = (int32_t)fib->fib_Date.ds_Minute;
    metadata->ticks = (int32_t)fib->fib_Date.ds_Tick;
    memcpy(metadata->name, fib->fib_FileName, name_length + 1);
    memcpy(metadata->comment, fib->fib_Comment, comment_length + 1);
    return RD_OK;
}

static int rd_check_object_type(const struct FileInfoBlock *fib)
{
    if (rd_is_link_type(fib->fib_DirEntryType))
    {
        return RD_DENIED;
    }
    if (rd_is_directory_type(fib->fib_DirEntryType) ||
        rd_is_regular_type(fib->fib_DirEntryType))
    {
        return RD_OK;
    }
    return RD_DENIED;
}

static int rd_check_readable(const struct FileInfoBlock *fib)
{
    /* DOS protection flags are active-low for the owner. Do not rely on a
       permissive handler to enforce the owner's explicit no-read bit. */
    return (((uint32_t)fib->fib_Protection & (uint32_t)FIBF_READ) != 0) ? RD_DENIED
                                                                        : RD_OK;
}

static int rd_walk_begin(struct rd_files *files, struct rd_walk *walk)
{
    BPTR root_current;

    memset(walk, 0, sizeof(*walk));
    if (!files || !files->root)
    {
        return RD_SESSION;
    }

    root_current = DupLock(files->root);
    if (!root_current)
    {
        return RD_IO;
    }

    walk->previous = CurrentDir(root_current);
    walk->current = root_current;
    walk->active = true;
    return RD_OK;
}

static void rd_walk_end(struct rd_walk *walk)
{
    BPTR active;

    if (!walk->active)
    {
        return;
    }

    active = CurrentDir(walk->previous);
    if (active)
    {
        UnLock(active);
    }
    walk->active = false;
    walk->current = BNULL;
}

static void rd_walk_advance(struct rd_walk *walk, BPTR next)
{
    BPTR previous = CurrentDir(next);

    if (previous)
    {
        UnLock(previous);
    }
    walk->current = next;
}

static bool rd_component_matches(const UBYTE *name, size_t name_capacity,
                                 const char *component, size_t component_length)
{
    size_t name_length;
    size_t i;

    if (!rd_field_length(name, name_capacity, &name_length) ||
        name_length != component_length)
    {
        return false;
    }

    /* DOS handlers commonly compare ASCII names without case sensitivity.
       Fold only for selecting an enumerated candidate; Lock() below receives
       the caller's original component and the FIB comparison still requires
       that Lock() resolved this exact entry. Other bytes remain byte-exact. */
    for (i = 0; i < component_length; ++i)
    {
        UBYTE entry_byte = name[i];
        UBYTE requested_byte = (UBYTE)component[i];

        if (entry_byte >= 'A' && entry_byte <= 'Z')
        {
            entry_byte = (UBYTE)(entry_byte + ('a' - 'A'));
        }
        if (requested_byte >= 'A' && requested_byte <= 'Z')
        {
            requested_byte = (UBYTE)(requested_byte + ('a' - 'A'));
        }
        if (entry_byte != requested_byte)
        {
            return false;
        }
    }
    return true;
}

/* ReadLink is the DOS-level no-follow check. A one-byte buffer is enough:
   -2 means that a link exists but its target did not fit. */
static int rd_check_not_softlink(BPTR parent, const char *name)
{
    const struct FileLock *parent_file_lock = (struct FileLock *)BADDR(parent);
    UBYTE target = 0;
    LONG result, error;

    if (!parent_file_lock || !parent_file_lock->fl_Task)
    {
        return RD_DENIED;
    }

    result = ReadLink(parent_file_lock->fl_Task, parent, (CONST_STRPTR)name,
                      (STRPTR)&target, sizeof(target));
    if (result >= 0 || result == -2)
    {
        return RD_DENIED;
    }

    error = (LONG)IoErr();
    if (error == ERROR_OBJECT_NOT_FOUND || error == ERROR_OBJECT_WRONG_TYPE ||
        error == ERROR_ACTION_NOT_KNOWN)
    {
        return RD_OK;
    }
    return RD_IO;
}

static int rd_verify_parent(BPTR child, BPTR expected_parent)
{
    BPTR parent = ParentDir(child);
    LONG same;

    if (!parent)
    {
        return RD_DENIED;
    }
    same = SameLock(parent, expected_parent);
    UnLock(parent);
    return same == LOCK_SAME ? RD_OK : RD_DENIED;
}

/* Walk the live parent chain after resolution. Immediate-parent checks during
   the walk do not detect an ancestor moved outside the pinned root afterward.
   DOS has no atomic openat/no-follow primitive, so this bounded recheck detects
   observable namespace changes without claiming an atomic namespace snapshot. */
static int rd_verify_root_ancestry(struct rd_files *files, BPTR target,
                                   struct FileInfoBlock *fib)
{
    BPTR current = DupLock(target);
    unsigned int depth;

    if (!current)
    {
        return RD_IO;
    }

    for (depth = 0; depth <= 64u; ++depth)
    {
        BPTR parent;
        LONG same = SameLock(current, files->root);

        if (same == LOCK_SAME)
        {
            UnLock(current);
            return RD_OK;
        }
        if (depth == 64u)
        {
            UnLock(current);
            return RD_LIMIT;
        }
        if (!Examine(current, fib))
        {
            UnLock(current);
            return RD_IO;
        }
        if (rd_check_object_type(fib) != RD_OK || rd_check_readable(fib) != RD_OK)
        {
            UnLock(current);
            return RD_DENIED;
        }
        parent = ParentDir(current);
        UnLock(current);
        if (!parent)
        {
            return RD_DENIED;
        }
        current = parent;
    }

    UnLock(current);
    return RD_LIMIT;
}

/* Lock one already-enumerated entry while the current directory is parent.
   Comparing the pre-lock entry with Examine() catches replacement races; the
   ParentDir check rejects resolved targets outside this exact parent. */
static int rd_lock_checked_entry(BPTR parent, const char *name,
                                 const struct FileInfoBlock *entry,
                                 struct FileInfoBlock *fib, BPTR *child_out)
{
    BPTR child;
    int status;

    status = rd_check_not_softlink(parent, name);
    if (status != RD_OK)
    {
        return status;
    }

    child = Lock((CONST_STRPTR)name, ACCESS_READ);
    if (!child)
    {
        return RD_CHANGED;
    }

    if (!Examine(child, fib))
    {
        UnLock(child);
        return RD_IO;
    }
    if (rd_is_link_type(fib->fib_DirEntryType) || !rd_fib_equal(entry, fib))
    {
        UnLock(child);
        return RD_CHANGED;
    }

    status = rd_check_object_type(fib);
    if (status == RD_OK)
    {
        status = rd_check_readable(fib);
    }
    if (status == RD_OK)
    {
        status = rd_verify_parent(child, parent);
    }
    if (status != RD_OK)
    {
        UnLock(child);
        return status;
    }

    *child_out = child;
    return RD_OK;
}

static int rd_unique_entry(BPTR parent, struct FileInfoBlock *fib,
                           const char *component, size_t component_length,
                           struct FileInfoBlock *entry)
{
    bool found = false;
    unsigned int scanned;

    for (scanned = 0; scanned < RD_FILE_ENUM_MAX; ++scanned)
    {
        if (!ExNext(parent, fib))
        {
            if ((LONG)IoErr() == ERROR_NO_MORE_ENTRIES)
            {
                return found ? RD_OK : RD_DENIED;
            }
            return RD_IO;
        }

        if (!rd_component_matches(fib->fib_FileName, sizeof(fib->fib_FileName), component,
                                  component_length))
        {
            continue;
        }

        if (found)
        {
            return RD_CHANGED;
        }
        *entry = *fib;
        found = true;
    }

    /* A bounded scan that did not observe EOF cannot prove the candidate is
       unique, so do not lock or return any entry from that partial listing. */
    return RD_LIMIT;
}

static int rd_find_child(BPTR parent, const char *component, size_t component_length,
                         struct FileInfoBlock *fib, BPTR *child_out,
                         struct FileInfoBlock *child_fib)
{
    struct FileInfoBlock entry;
    int status;

    if (!Examine(parent, fib))
    {
        return RD_IO;
    }
    if (!rd_is_directory_type(fib->fib_DirEntryType))
    {
        return RD_DENIED;
    }
    status = rd_check_readable(fib);
    if (status != RD_OK)
    {
        return status;
    }

    status = rd_unique_entry(parent, fib, component, component_length, &entry);
    if (status != RD_OK)
    {
        return status;
    }
    if (rd_is_link_type(entry.fib_DirEntryType) || rd_check_object_type(&entry) != RD_OK)
    {
        return RD_DENIED;
    }

    /* Preserve entry separately from the ExNext cursor FIB above. Lock the
       original component, then verify that it resolved to this unique entry. */
    status = rd_lock_checked_entry(parent, component, &entry, fib, child_out);
    if (status != RD_OK)
    {
        return status;
    }
    *child_fib = *fib;
    return RD_OK;
}

static int rd_resolve_root(struct rd_files *files, struct FileInfoBlock *fib,
                           BPTR *target_out, struct FileInfoBlock *target_fib)
{
    int status;
    BPTR target = DupLock(files->root);
    if (!target)
    {
        return RD_IO;
    }
    if (!Examine(target, fib))
    {
        UnLock(target);
        return RD_IO;
    }
    status = rd_check_object_type(fib);
    if (status == RD_OK)
    {
        status = rd_check_readable(fib);
    }
    if (status != RD_OK)
    {
        UnLock(target);
        return status;
    }
    *target_fib = *fib;
    *target_out = target;
    return RD_OK;
}

static int rd_resolve(struct rd_files *files, const char *relative, struct rd_walk *walk,
                      struct FileInfoBlock *fib, BPTR *target_out,
                      struct FileInfoBlock *target_fib)
{
    size_t path_length, position = 0;
    int status;

    if (!rd_valid_relative(relative))
    {
        return RD_BAD_REQUEST;
    }

    status = rd_walk_begin(files, walk);
    if (status != RD_OK)
    {
        return status;
    }

    path_length = strnlen(relative, RD_PATH_MAX);
    if (!path_length)
    {
        return rd_resolve_root(files, fib, target_out, target_fib);
    }

    while (position < path_length)
    {
        char component[sizeof(fib->fib_FileName)];
        size_t start = position, component_length;
        BPTR child = BNULL;
        bool final;

        while (position < path_length && relative[position] != '/')
        {
            ++position;
        }
        component_length = position - start;
        if (!component_length ||
            !rd_copy_at(component, sizeof(component) - 1, 0, relative + start,
                        component_length))
        {
            return RD_BAD_REQUEST;
        }
        component[component_length] = '\0';
        final = position == path_length;
        if (!final)
        {
            ++position;
        }

        status = rd_find_child(walk->current, component, component_length, fib, &child,
                               target_fib);
        if (status != RD_OK)
        {
            return status;
        }

        if (final)
        {
            *target_out = child;
            return RD_OK;
        }

        if (!rd_is_directory_type(target_fib->fib_DirEntryType))
        {
            UnLock(child);
            return RD_DENIED;
        }
        rd_walk_advance(walk, child);
    }

    return RD_BAD_REQUEST;
}

static int rd_next_entry(BPTR directory, struct FileInfoBlock *fib)
{
    if (ExNext(directory, fib))
    {
        return 1;
    }
    return (LONG)IoErr() == ERROR_NO_MORE_ENTRIES ? 0 : -1;
}

struct rd_files *rd_files_open(const char *trusted_root)
{
    struct rd_files *files = NULL;
    struct FileInfoBlock *fib = NULL;
    BPTR root = BNULL;

    if (!trusted_root || !*trusted_root)
    {
        return NULL;
    }

    root = Lock((CONST_STRPTR)trusted_root, ACCESS_READ);
    if (!root)
    {
        return NULL;
    }
    fib = AllocDosObject(DOS_FIB, NULL);
    if (!fib || !Examine(root, fib) || !rd_is_directory_type(fib->fib_DirEntryType) ||
        rd_check_readable(fib) != RD_OK)
    {
        goto cleanup;
    }

    files = AllocVec(sizeof(*files), MEMF_PUBLIC | MEMF_CLEAR);
    if (!files)
    {
        goto cleanup;
    }
    files->root = root;
    root = BNULL;

cleanup:
    if (fib)
    {
        FreeDosObject(DOS_FIB, fib);
    }
    if (root)
    {
        UnLock(root);
    }
    return files;
}

void rd_files_close(struct rd_files *files)
{
    if (!files)
    {
        return;
    }
    if (files->root)
    {
        UnLock(files->root);
    }
    FreeVec(files);
}

/* Each operation owns one walk, one target lock and a reusable DOS FIB.
 * Always restore CurrentDir before returning control to the transport. */
struct rd_target
{
    struct rd_walk walk;
    BPTR lock;
    struct FileInfoBlock identity;
    struct FileInfoBlock *scratch;
};

static void rd_target_close(struct rd_target *target)
{
    if (target->lock)
    {
        UnLock(target->lock);
    }
    rd_walk_end(&target->walk);
    if (target->scratch)
    {
        FreeDosObject(DOS_FIB, target->scratch);
    }
}

static int rd_recheck(struct rd_files *files, BPTR lock,
                      const struct FileInfoBlock *expected, struct FileInfoBlock *fib)
{
    int status = rd_verify_root_ancestry(files, lock, fib);
    if (status != RD_OK)
    {
        return status;
    }
    if (!Examine(lock, fib))
    {
        return RD_IO;
    }
    return rd_fib_equal(expected, fib) ? RD_OK : RD_CHANGED;
}

static int rd_target_open(struct rd_files *files, const char *relative,
                          struct rd_target *target)
{
    int status;

    if (!rd_valid_relative(relative))
    {
        return RD_BAD_REQUEST;
    }
    target->scratch = AllocDosObject(DOS_FIB, NULL);
    if (!target->scratch)
    {
        return RD_IO;
    }
    status = rd_resolve(files, relative, &target->walk, target->scratch, &target->lock,
                        &target->identity);
    if (status != RD_OK)
    {
        return status;
    }
    return rd_recheck(files, target->lock, &target->identity, target->scratch);
}

static int rd_publish_metadata(struct rd_files *files, BPTR lock,
                               struct FileInfoBlock *fib, struct rd_metadata *metadata)
{
    struct rd_metadata candidate;
    int status = rd_metadata_from_fib(fib, &candidate);

    if (status == RD_OK)
    {
        status = rd_verify_root_ancestry(files, lock, fib);
    }
    if (status == RD_OK)
    {
        *metadata = candidate;
    }
    return status;
}

int rd_files_stat(struct rd_files *files, const char *relative,
                  struct rd_metadata *metadata)
{
    struct rd_target target = {0};
    int status;

    if (!metadata)
    {
        return RD_BAD_REQUEST;
    }
    status = rd_target_open(files, relative, &target);
    if (status == RD_OK)
    {
        status = rd_publish_metadata(files, target.lock, target.scratch, metadata);
    }
    rd_target_close(&target);
    return status;
}

static int rd_entry_at(struct rd_target *dir, uint32_t index)
{
    BPTR current;

    if (!rd_is_directory_type(dir->identity.fib_DirEntryType) ||
        rd_check_readable(&dir->identity) != RD_OK)
    {
        return RD_DENIED;
    }
    current = DupLock(dir->lock);
    if (!current)
    {
        return RD_IO;
    }
    rd_walk_advance(&dir->walk, current);
    if (!Examine(dir->lock, dir->scratch))
    {
        return RD_IO;
    }
    for (uint32_t i = 0; i <= index; ++i)
    {
        int next = rd_next_entry(dir->lock, dir->scratch);
        if (next != 1)
        {
            return next == 0 ? RD_END : RD_IO;
        }
    }
    return rd_check_object_type(dir->scratch);
}

static int rd_child_metadata(struct rd_files *files, struct rd_target *dir,
                             struct rd_metadata *metadata)
{
    struct FileInfoBlock entry = *dir->scratch;
    const char *name = (const char *)entry.fib_FileName;
    size_t length;
    BPTR child = BNULL;
    int status;

    if (!rd_field_length(entry.fib_FileName, sizeof(entry.fib_FileName), &length))
    {
        return RD_IO;
    }
    /* An enumerated name is a single component, never a DOS path. */
    if (!length || !rd_valid_relative(name) || strchr(name, '/'))
    {
        return RD_DENIED;
    }
    status = rd_lock_checked_entry(dir->lock, name, &entry, dir->scratch, &child);
    if (status != RD_OK)
    {
        return status;
    }
    status = rd_recheck(files, child, &entry, dir->scratch);
    if (status == RD_OK)
    {
        status = rd_publish_metadata(files, child, dir->scratch, metadata);
    }
    UnLock(child);
    return status;
}

int rd_files_list(struct rd_files *files, const char *relative, uint32_t index,
                  struct rd_metadata *metadata)
{
    struct rd_target directory = {0};
    int status;

    if (!metadata || !rd_valid_relative(relative))
    {
        return RD_BAD_REQUEST;
    }
    if (index >= RD_FILE_ENUM_MAX)
    {
        return RD_LIMIT;
    }

    status = rd_target_open(files, relative, &directory);
    if (status == RD_OK)
    {
        status = rd_entry_at(&directory, index);
    }
    if (status == RD_OK)
    {
        status = rd_child_metadata(files, &directory, metadata);
    }
    rd_target_close(&directory);
    return status;
}

static int rd_check_range(const struct FileInfoBlock *fib, uint32_t offset,
                          uint32_t length)
{
    uint32_t size;
    if (!rd_is_regular_type(fib->fib_DirEntryType) || rd_check_readable(fib) != RD_OK)
    {
        return RD_DENIED;
    }
    if (!rd_fib_size_long(fib, &size))
    {
        return RD_LIMIT;
    }
    return offset > size || length > size - offset ? RD_BAD_REQUEST : RD_OK;
}

static int rd_check_handle(struct rd_target *target, BPTR file)
{
    BPTR lock = DupLockFromFH(file);
    if (!lock)
    {
        return RD_IO;
    }
    LONG same = SameLock(target->lock, lock);
    UnLock(lock);
    if (same != LOCK_SAME)
    {
        return RD_CHANGED;
    }

    if (!ExamineFH(file, target->scratch))
    {
        return RD_IO;
    }
    if (!rd_is_regular_type(target->scratch->fib_DirEntryType) ||
        rd_check_readable(target->scratch) != RD_OK)
    {
        return RD_DENIED;
    }
    return rd_fib_equal(&target->identity, target->scratch) ? RD_OK : RD_CHANGED;
}

static int rd_read_range(BPTR file, uint32_t offset, uint8_t *data, size_t remaining)
{
    if (Seek(file, (LONG)offset, OFFSET_BEGINNING) == -1)
    {
        return RD_IO;
    }
    while (remaining)
    {
        size_t part = remaining < RD_FILE_READ_CHUNK ? remaining : RD_FILE_READ_CHUNK;
        LONG got = Read(file, data, (LONG)part);
        if (got < 0 || (size_t)got > part)
        {
            return RD_IO;
        }
        if (!got)
        {
            return RD_CHANGED;
        }
        remaining -= (size_t)got;
        data += got;
    }
    return RD_OK;
}

static int rd_copy_locked(struct rd_target *target, uint32_t offset, uint8_t *data,
                          uint32_t length)
{
    BPTR copy = DupLock(target->lock);
    if (!copy)
    {
        return RD_IO;
    }
    BPTR file = OpenFromLock(copy);
    if (!file)
    {
        UnLock(copy);
        return RD_IO;
    }
    /* OpenFromLock consumes copy on success. Never reopen by path. */
    int status = rd_check_handle(target, file);
    if (status == RD_OK)
    {
        status = rd_read_range(file, offset, data, length);
    }
    if (status == RD_OK)
    {
        if (!ExamineFH(file, target->scratch))
        {
            status = RD_IO;
        }
        else if (!rd_fib_equal(&target->identity, target->scratch))
        {
            status = RD_CHANGED;
        }
    }
    return Close(file) ? status : RD_IO;
}

static int rd_snapshot_locked(struct rd_files *files, struct rd_target *target,
                              uint32_t offset, uint32_t length, struct rd_snapshot *out)
{
    int status = rd_check_range(&target->identity, offset, length);
    if (status != RD_OK)
    {
        return status;
    }
    uint8_t *data = AllocVec(length ? length : 1u, MEMF_PUBLIC);
    if (!data)
    {
        return RD_IO;
    }
    status = rd_copy_locked(target, offset, data, length);
    if (status == RD_OK)
    {
        status = rd_verify_root_ancestry(files, target->lock, target->scratch);
    }
    if (status == RD_OK)
    {
        out->data = data;
        out->size = length;
    }
    else
    {
        FreeVec(data);
    }
    return status;
}

int rd_files_snapshot(struct rd_files *files, const char *relative, uint32_t offset,
                      uint32_t length, struct rd_snapshot *snapshot)
{
    struct rd_target target = {0};
    int status;

    if (!snapshot || snapshot->data || !rd_valid_relative(relative))
    {
        return RD_BAD_REQUEST;
    }
    *snapshot = (struct rd_snapshot){0};
    if (length > RD_SNAPSHOT_MAX)
    {
        return RD_LIMIT;
    }
    if ((uint64_t)offset + length > INT32_MAX)
    {
        return RD_BAD_REQUEST;
    }

    status = rd_target_open(files, relative, &target);
    if (status == RD_OK)
    {
        status = rd_snapshot_locked(files, &target, offset, length, snapshot);
    }
    rd_target_close(&target);
    return status;
}
