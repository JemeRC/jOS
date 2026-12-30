// File: ./jLibC/include/sys/stat.h
// ==============================================================================
// jLibC File Status and Metadata Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares POSIX file metadata structures, S_IF* file-type masks,
//              S_IS* test predicates, and status/directory entry points exposed
//              by the current jOS VFS.
// ==============================================================================

#ifndef JOS_JLIBC_SYS_STAT_H
#define JOS_JLIBC_SYS_STAT_H

#include <fcntl.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. FUNDAMENTAL TYPES AND METADATA STRUCT
// ==============================================================================

// Unsigned 64-bit inode identifier exposed by the jOS VFS.
typedef uint64_t ino_t;

// File metadata snapshot populated by stat() and fstat().
struct stat {
    ino_t  st_ino;   // Inode number uniquely identifying the VFS node.
    mode_t st_mode;  // Node file type (and permission bits, when supported).
    off_t  st_size;  // Logical size in bytes.
};


// ==============================================================================
// 1. FILE TYPE CONSTANTS AND TEST MACROS
// ==============================================================================

// Bitmask isolating the file type field inside st_mode.
#define S_IFMT      0170000U

// File type values encoded within the S_IFMT bitmask.
#define S_IFIFO     0010000U  // FIFO / pipe node.
#define S_IFCHR     0020000U  // Character device node.
#define S_IFDIR     0040000U  // Directory node.
#define S_IFREG     0100000U  // Regular file node.

// File type test predicates operating on a st_mode value.
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
#define S_ISCHR(m)  (((m) & S_IFMT) == S_IFCHR)
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)


// ==============================================================================
// 2. FILE STATUS AND DIRECTORY OPERATIONS
// ==============================================================================

// Queries metadata for the VFS node at path and writes it into *out.
// Returns 0 on success, or -1 with errno set on failure.
int stat(const char* path, struct stat* out);

// Queries metadata for the open file descriptor fd and writes it into *out.
// Returns 0 on success, or -1 with errno set on failure.
int fstat(int fd, struct stat* out);

// Creates a directory at path with the requested mode bits.
// Note: The current jOS VFS ignores the requested permission bits.
// Returns 0 on success, or -1 with errno set on failure.
int mkdir(const char* path, mode_t mode);

#ifdef __cplusplus
}
#endif

#endif