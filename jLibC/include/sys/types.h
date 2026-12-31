// File: ./jLibC/include/sys/types.h
// ==============================================================================
// jLibC POSIX System Data Types Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Centralizes POSIX primitive typedefs aligned with jLibC headers
//              and jOS kernel ABI widths using shared JOS_*_DEFINED guards.
// ==============================================================================

#ifndef JOS_JLIBC_SYS_TYPES_H
#define JOS_JLIBC_SYS_TYPES_H

#include <stddef.h>
#include <stdint.h>

// ==============================================================================
// 0. BYTE COUNTS, OFFSETS & FILESYSTEM IDENTIFIERS
// ==============================================================================

#ifndef JOS_SSIZE_T_DEFINED
#define JOS_SSIZE_T_DEFINED
// Signed byte count capable of holding -1 for errors.
typedef int64_t ssize_t;
#endif

#ifndef JOS_OFF_T_DEFINED
#define JOS_OFF_T_DEFINED
// Signed 64-bit file offset matching jOS VFS sizes.
typedef int64_t off_t;
#endif

#ifndef JOS_INO_T_DEFINED
#define JOS_INO_T_DEFINED
// 64-bit file serial (inode) number.
typedef uint64_t ino_t;
#endif

#ifndef JOS_DEV_T_DEFINED
#define JOS_DEV_T_DEFINED
// Device identifier.
typedef uint64_t dev_t;
#endif

#ifndef JOS_NLINK_T_DEFINED
#define JOS_NLINK_T_DEFINED
// Hard link count.
typedef uint64_t nlink_t;
#endif

#ifndef JOS_MODE_T_DEFINED
#define JOS_MODE_T_DEFINED
// File type and permission bits (matches SysStat.mode).
typedef uint32_t mode_t;
#endif

#ifndef JOS_BLKSIZE_T_DEFINED
#define JOS_BLKSIZE_T_DEFINED
// Preferred filesystem I/O block size.
typedef int64_t blksize_t;
#endif

#ifndef JOS_BLKCNT_T_DEFINED
#define JOS_BLKCNT_T_DEFINED
// Number of allocated filesystem blocks.
typedef int64_t blkcnt_t;
#endif

#ifndef JOS_FSBLKCNT_T_DEFINED
#define JOS_FSBLKCNT_T_DEFINED
// Filesystem block count.
typedef uint64_t fsblkcnt_t;
#endif

#ifndef JOS_FSFILCNT_T_DEFINED
#define JOS_FSFILCNT_T_DEFINED
// Filesystem file/inode count.
typedef uint64_t fsfilcnt_t;
#endif


// ==============================================================================
// 1. PROCESS, IDENTITY & TIME TYPES
// ==============================================================================

#ifndef JOS_PID_T_DEFINED
#define JOS_PID_T_DEFINED
// Process identifier (signed 32-bit int).
typedef int32_t pid_t;
#endif

#ifndef JOS_ID_T_DEFINED
#define JOS_ID_T_DEFINED
// Generic identifier capable of holding uid_t, gid_t, or pid_t.
typedef uint32_t id_t;
#endif

#ifndef JOS_UID_T_DEFINED
#define JOS_UID_T_DEFINED
// User identifier.
typedef uint32_t uid_t;
#endif

#ifndef JOS_GID_T_DEFINED
#define JOS_GID_T_DEFINED
// Group identifier.
typedef uint32_t gid_t;
#endif

#ifndef JOS_TIME_T_DEFINED
#define JOS_TIME_T_DEFINED
// Signed 64-bit time in seconds.
typedef int64_t time_t;
#endif

#ifndef JOS_CLOCK_T_DEFINED
#define JOS_CLOCK_T_DEFINED
// Processor/monotonic clock tick count.
typedef int64_t clock_t;
#endif

#ifndef JOS_SUSECONDS_T_DEFINED
#define JOS_SUSECONDS_T_DEFINED
// Signed microsecond interval.
typedef int64_t suseconds_t;
#endif

#ifndef JOS_USECONDS_T_DEFINED
#define JOS_USECONDS_T_DEFINED
// Unsigned microsecond interval.
typedef uint64_t useconds_t;
#endif

#ifndef JOS_KEY_T_DEFINED
#define JOS_KEY_T_DEFINED
// IPC key type.
typedef int32_t key_t;
#endif

#ifndef JOS_CADDR_T_DEFINED
#define JOS_CADDR_T_DEFINED
// Legacy core address pointer type.
typedef char* caddr_t;
#endif

#endif