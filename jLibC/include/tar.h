// File: ./jLibC/include/tar.h
// ==============================================================================
// jLibC Extended Tar Definitions Header (POSIX.1)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines POSIX ustar archive magic, version, entry typeflag
//              characters, and permission/mode bit constants.
// ==============================================================================

#ifndef JOS_JLIBC_TAR_H
#define JOS_JLIBC_TAR_H

// ==============================================================================
// 0. ARCHIVE MAGIC & VERSION
// ==============================================================================

#define TMAGIC   "ustar"  // ustar indicator including trailing NUL.
#define TMAGLEN  6        // Length of TMAGIC including NUL.
#define TVERSION "00"     // ustar version (not NUL-terminated).
#define TVERSLEN 2        // Length of TVERSION.


// ==============================================================================
// 1. TYPEFLAG VALUES
// ==============================================================================

#define REGTYPE  '0'      // Regular file.
#define AREGTYPE '\0'     // Regular file (legacy NUL encoding).
#define LNKTYPE  '1'      // Hard link.
#define SYMTYPE  '2'      // Symbolic link.
#define CHRTYPE  '3'      // Character special device.
#define BLKTYPE  '4'      // Block special device.
#define DIRTYPE  '5'      // Directory.
#define FIFOTYPE '6'      // FIFO special file.
#define CONTTYPE '7'      // Contiguous file (reserved).


// ==============================================================================
// 2. MODE FIELD BIT CONSTANTS
// ==============================================================================

#define TSUID    04000    // Set UID on execution.
#define TSGID    02000    // Set GID on execution.
#define TSVTX    01000    // On directories, restricted deletion flag.
#define TUREAD   00400    // Read by owner.
#define TUWRITE  00200    // Write by owner.
#define TUEXEC   00100    // Execute/search by owner.
#define TGREAD   00040    // Read by group.
#define TGWRITE  00020    // Write by group.
#define TGEXEC   00010    // Execute/search by group.
#define TOREAD   00004    // Read by others.
#define TOWRITE  00002    // Write by others.
#define TOEXEC   00001    // Execute/search by others.

#endif