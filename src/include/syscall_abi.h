// File: ./src/include/syscall_abi.h
// ==============================================================================
// jOS System Call ABI Header
// Target:      Shared between Kernel and future User-Mode programs
// Description: Defines syscall numbers, standard stdio file descriptors,
//              open/seek flags, error codes, and fixed-layout stat/dirent
//              structures independent of internal kernel types.
// ==============================================================================

#ifndef JOS_SYSCALL_ABI_H
#define JOS_SYSCALL_ABI_H

#include <bootinfo.h>

// Standard pre-opened file descriptors for user processes.
#define SYS_FD_STDIN         0
#define SYS_FD_STDOUT        1
#define SYS_FD_STDERR        2

// Path and filename bounds matching the kernel VFS.
#define SYS_NAME_MAX         63U
#define SYS_PATH_MAX         256U

#define SYS_ARGC_MAX         16U
#define SYS_ARG_MAX          128U

// System call numbers.
#define SYS_EXIT             0U
#define SYS_WRITE            1U
#define SYS_READ             2U
#define SYS_OPEN             3U
#define SYS_CLOSE            4U
#define SYS_SEEK             5U
#define SYS_STAT             6U
#define SYS_FSTAT            7U
#define SYS_MKDIR            8U
#define SYS_UNLINK           9U
#define SYS_READDIR          10U
#define SYS_YIELD            11U
#define SYS_SLEEP_MS         12U
#define SYS_GETPID           13U
#define SYS_UPTIME_MS        14U
#define SYS_SPAWN            15U
#define SYS_WAIT             16U
#define SYS_COUNT            17U

// Negative error codes (0..(-12) mirror VFS_ERR_* exactly).
#define SYS_OK                0
#define SYS_ERR_INVAL        -1
#define SYS_ERR_NOENT        -2
#define SYS_ERR_EXIST        -3
#define SYS_ERR_ISDIR        -4
#define SYS_ERR_NOTDIR       -5
#define SYS_ERR_NOTEMPTY     -6
#define SYS_ERR_ACCESS       -7
#define SYS_ERR_NOMEM        -8
#define SYS_ERR_BUSY         -9
#define SYS_ERR_NAMETOOLONG  -10
#define SYS_ERR_NOSYS        -11
#define SYS_ERR_FBIG         -12
#define SYS_ERR_BADF         -13
#define SYS_ERR_MFILE        -14
#define SYS_ERR_FAULT        -15

// Open flags (mirror VFS_O_*).
#define SYS_O_RDONLY         (1U << 0)
#define SYS_O_WRONLY         (1U << 1)
#define SYS_O_RDWR           (SYS_O_RDONLY | SYS_O_WRONLY)
#define SYS_O_CREAT          (1U << 2)
#define SYS_O_TRUNC          (1U << 3)
#define SYS_O_APPEND         (1U << 4)
#define SYS_O_EXCL           (1U << 5)
#define SYS_O_ALL            (SYS_O_RDWR | SYS_O_CREAT | SYS_O_TRUNC | \
                              SYS_O_APPEND | SYS_O_EXCL)

// Seek origins (mirror VFS_SEEK_*).
#define SYS_SEEK_SET         0
#define SYS_SEEK_CUR         1
#define SYS_SEEK_END         2

// Fixed-width node type codes (matches VfsNodeType values).
#define SYS_NODE_FILE        1U
#define SYS_NODE_DIR         2U
#define SYS_NODE_DEV         3U

typedef struct SysStat {
    UINT64 ino;
    UINT32 type;
    UINT32 mode;
    UINT64 size;
} SysStat;

typedef struct SysDirent {
    UINT64 ino;
    UINT32 type;
    UINT32 reserved;
    UINT64 size;
    char   name[SYS_NAME_MAX + 1U];
} SysDirent;

#endif