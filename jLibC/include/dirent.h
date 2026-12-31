// File: ./jLibC/include/dirent.h
// ==============================================================================
// jLibC Directory Traversal Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares opaque DIR streams, struct dirent, POSIX directory
//              entry type constants (DT_*), and directory iteration routines
//              aligned with jOS VFS path limits (FILENAME_MAX = 256).
// ==============================================================================

#ifndef JOS_JLIBC_DIRENT_H
#define JOS_JLIBC_DIRENT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. CONSTANTS AND FUNDAMENTAL TYPES
// ==============================================================================

// Maximum filename buffer length in struct dirent (matches FILENAME_MAX / SYS_PATH_MAX).
#define _JLIBC_DIRENT_NAME_MAX 256

// Standard POSIX/BSD directory entry type values stored in d_type.
#define DT_UNKNOWN 0   // Entry type unknown or unsupported by filesystem.
#define DT_FIFO    1   // Named pipe (FIFO).
#define DT_CHR     2   // Character device.
#define DT_DIR     4   // Directory.
#define DT_BLK     6   // Block device.
#define DT_REG     8   // Regular file.
#define DT_LNK     10  // Symbolic link.
#define DT_SOCK    12  // Socket.

#ifndef JOS_INO_T_DEFINED
#define JOS_INO_T_DEFINED
// 64-bit file serial (inode) number.
typedef uint64_t ino_t;
#endif

#ifndef JOS_OFF_T_DEFINED
#define JOS_OFF_T_DEFINED
// Signed 64-bit offset matching jOS VFS sizes.
typedef int64_t off_t;
#endif

#ifndef JOS_SSIZE_T_DEFINED
#define JOS_SSIZE_T_DEFINED
// Signed byte count capable of holding -1 for errors.
typedef int64_t ssize_t;
#endif

// Directory entry returned by readdir(). Storage is owned by the DIR stream.
struct dirent {
    ino_t          d_ino;                         // File serial number.
    off_t          d_off;                         // Cookie/offset to next entry.
    unsigned short d_reclen;                      // Record length in bytes.
    unsigned char  d_type;                        // Entry type (DT_* constant).
    char           d_name[_JLIBC_DIRENT_NAME_MAX]; // NUL-terminated entry name.
};

// Opaque directory stream object; internal layout lives in src/dirent/.
typedef struct _JLIBC_DIR DIR;


// ==============================================================================
// 1. DIRECTORY STREAM OPERATIONS
// ==============================================================================
// Note: readdir_r() is intentionally omitted (deprecated in POSIX); use readdir().

// Opens a directory stream for the directory at name.
// Returns a DIR pointer on success, or NULL with errno set on failure.
DIR* opendir(const char* name);

// Wraps an already open directory file descriptor fd in a DIR stream.
// On success, ownership of fd transfers to the returned DIR stream.
DIR* fdopendir(int fd);

// Reads the next entry from dirp into stream-owned storage.
// Returns NULL at end-of-directory (leaving errno unchanged) or on error.
struct dirent* readdir(DIR* dirp);

// Closes dirp and its underlying descriptor.
// Returns 0 on success, or -1 with errno set on error.
int closedir(DIR* dirp);

// Resets dirp to the beginning of the directory stream.
void rewinddir(DIR* dirp);

// Returns the current position cookie in dirp, or -1L with errno set on error.
long telldir(DIR* dirp);

// Repositions dirp to a location previously returned by telldir(dirp).
void seekdir(DIR* dirp, long loc);

// Returns the underlying file descriptor associated with dirp,
// or -1 with errno = EBADF if dirp is invalid.
int dirfd(DIR* dirp);

#ifdef __cplusplus
}
#endif

#endif