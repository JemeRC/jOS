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
// CHDIR(path) returns zero. GETCWD(buf, capacity) returns the length
// excluding NUL, or NAMETOOLONG without touching a short destination.
#define SYS_CHDIR            17U
#define SYS_GETCWD           18U
#define SYS_RENAME           19U  // Regular files, same filesystem, no overwrite
#define SYS_ENV_GET          20U  // (slot, SysEnvVar*), empty slot has name[0] == 0
#define SYS_ENV_SET          21U  // (name, value), NULL value removes the variable
#define SYS_CLEAR            22U
#define SYS_PS               23U
#define SYS_FREE_PAGES       24U
#define SYS_KILL             25U  // Request interruption of a direct user child
#define SYS_FTRUNCATE        26U
#define SYS_FCNTL            27U
#define SYS_DUP2             28U
#define SYS_GETPPID          29U
#define SYS_PIPE             30U  // (int fds[2])
#define SYS_BRK              31U  // (new_break), zero queries the current break
#define SYS_MOUNT            32U  // (partition, directory, read_only)
#define SYS_UMOUNT           33U  // (directory)
#define SYS_SYNC             34U
#define SYS_FSINFO           35U  // (index, SysFsInfo*), 1 if present, 0 at end
#define SYS_COUNT            36U

#define SYS_FS_FAT32 1U
#define SYS_FS_EXT2  2U

typedef struct SysFsInfo {
    UINT64 bytes, free_bytes;
    UINT32 read_only;
    char device[16];
    char path[SYS_PATH_MAX];
    UINT32 kind;  // Occupies the original four bytes of tail padding.
} SysFsInfo;

static inline const char* sys_fs_name(UINT32 kind) {
    switch (kind) {
        case SYS_FS_FAT32: return "FAT32";
        case SYS_FS_EXT2:  return "ext2";
        default:           return "unknown";
    }
}

// A private, initially empty user heap. Only committed pages consume frames.
#define SYS_HEAP_BASE        0x02000000ULL
#define SYS_HEAP_LIMIT       0x02400000ULL
#define SYS_PIPE_BUF         256U

#define SYS_F_DUPFD          0U
#define SYS_F_GETFD          1U
#define SYS_F_SETFD          2U
#define SYS_F_GETFL          3U
#define SYS_F_SETFL          4U
#define SYS_FD_CLOEXEC       1U

// Optional third arguments to SPAWN and WAIT. Zero preserves Alpha IV behavior.
#define SYS_SPAWN_BACKGROUND 1U
#define SYS_SPAWN_PIPELINE   2U   // Part of the foreground shell pipeline
#define SYS_SPAWN_LINUX      4U   // Explicit Linux 64-bit syscall personality
#define SYS_WAIT_NOHANG      1U   // WAIT returns zero if the child is still running

#define SYS_ENV_MAX          12U
#define SYS_ENV_NAME         24U
#define SYS_ENV_VALUE        128U
typedef struct SysEnvVar {
    char name[SYS_ENV_NAME];
    char value[SYS_ENV_VALUE];
} SysEnvVar;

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
#define SYS_ERR_PIPE         -16
#define SYS_ERR_SPIPE        -17
#define SYS_ERR_ARCH         -18
#define SYS_ERR_DARWIN       -19
#define SYS_ERR_INSTALLER    -20
#define SYS_ERR_WINRT        -21
#define SYS_ERR_ABI          -22
#define SYS_ERR_IO           -23
#define SYS_ERR_NOSPC        -24
#define SYS_ERR_ANDROID      -25
#define SYS_ERR_IOS          -26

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
#define SYS_NODE_PIPE        4U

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
