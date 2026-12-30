// File: ./jLibC/include/glob.h
// ==============================================================================
// jLibC Pathname Expansion Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares glob_t, GLOB_* flags/errors, glob(), and globfree().
// ==============================================================================

#ifndef JOS_JLIBC_GLOB_H
#define JOS_JLIBC_GLOB_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
    #define _JLIBC_RESTRICT
#else
    #define _JLIBC_RESTRICT restrict
#endif

// ==============================================================================
// 0. FLAGS & ERROR CODES
// ==============================================================================

#define GLOB_ERR      0x0001  // Abort immediately on directory read error.
#define GLOB_MARK     0x0002  // Append '/' to each matched directory name.
#define GLOB_NOSORT   0x0004  // Do not sort returned pathnames.
#define GLOB_DOOFFS   0x0008  // Reserve gl_offs leading NULL slots in gl_pathv.
#define GLOB_NOCHECK  0x0010  // Return pattern itself when nothing matches.
#define GLOB_APPEND   0x0020  // Append matches to a previous glob() result.
#define GLOB_NOESCAPE 0x0040  // Disable backslash escaping in pattern.
#define GLOB_PERIOD   0x0080  // Allow leading '.' to match wildcards (ext.).

#define GLOB_NOSPACE  1       // Memory allocation failed.
#define GLOB_ABORTED  2       // Scan aborted due to read error / errfunc.
#define GLOB_NOMATCH  3       // No pathname matched pattern.
#define GLOB_NOSYS    4       // Unsupported operation.


// ==============================================================================
// 1. RESULT STRUCTURE & ENTRY POINTS
// ==============================================================================

typedef struct {
    size_t gl_pathc;  // Count of matched paths (excluding gl_offs slots).
    char** gl_pathv;  // NULL-terminated list of matched pathnames.
    size_t gl_offs;   // Leading NULL slots reserved when GLOB_DOOFFS is set.
} glob_t;

// Expands pattern into matching pathnames stored in *pglob.
int glob(const char* _JLIBC_RESTRICT pattern,
         int flags,
         int (*errfunc)(const char* epath, int eerrno),
         glob_t* _JLIBC_RESTRICT pglob);

// Releases memory allocated by glob() for *pglob.
void globfree(glob_t* pglob);

#undef _JLIBC_RESTRICT

#ifdef __cplusplus
}
#endif

#endif