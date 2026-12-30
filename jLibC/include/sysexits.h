// File: ./jLibC/include/sysexits.h
// ==============================================================================
// jLibC Standard Program Exit Codes Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines BSD/sendmail conventional exit status codes (EX_*) for
//              command-line utilities.
// ==============================================================================

#ifndef JOS_JLIBC_SYSEXITS_H
#define JOS_JLIBC_SYSEXITS_H

// ==============================================================================
// 0. EXIT STATUS CONSTANTS
// ==============================================================================

#define EX_OK          0   // Successful termination.

#define EX__BASE       64  // Base value for error messages.

#define EX_USAGE       64  // Command-line usage error.
#define EX_DATAERR     65  // Data format error.
#define EX_NOINPUT     66  // Cannot open input.
#define EX_NOUSER      67  // Addressee unknown.
#define EX_NOHOST      68  // Host name unknown.
#define EX_UNAVAILABLE 69  // Service unavailable.
#define EX_SOFTWARE    70  // Internal software error.
#define EX_OSERR       71  // System error (e.g., cannot fork).
#define EX_OSFILE      72  // Critical OS file missing.
#define EX_CANTCREAT   73  // Cannot create (user) output file.
#define EX_IOERR       74  // Input/output error.
#define EX_TEMPFAIL    75  // Temporary failure; user is invited to retry.
#define EX_PROTOCOL    76  // Remote error in protocol.
#define EX_NOPERM      77  // Permission denied.
#define EX_CONFIG      78  // Configuration error.

#define EX__MAX        78  // Maximum listed value.

#endif