// File: ./jLibC/include/libgen.h
// ==============================================================================
// jLibC Pathname Parsing Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares POSIX pathname-splitting helpers dirname() and
//              basename(). Both functions may modify their input buffer.
// ==============================================================================

#ifndef JOS_JLIBC_LIBGEN_H
#define JOS_JLIBC_LIBGEN_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. PATHNAME DECOMPOSITION
// ==============================================================================
// POSIX contract: both routines may overwrite characters inside path (do not
// pass string literals) and may return pointers to statically allocated strings
// (e.g., "." or "/") when path is NULL, empty, or contains only slashes.

// Returns the final component of path with trailing '/' characters removed.
// Returns "." if path is NULL or "", and "/" if path consists solely of '/'.
char* basename(char* path);

// Returns the parent directory portion of path with trailing '/' removed.
// Returns "." if path is NULL, "", or contains no '/', and "/" for root paths.
char* dirname(char* path);

#ifdef __cplusplus
}
#endif

#endif