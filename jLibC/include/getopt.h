// File: ./jLibC/include/getopt.h
// ==============================================================================
// jLibC Command-Line Option Parsing Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares POSIX getopt() option parsing state and routines plus
//              GNU-compatible long-option parsing (getopt_long / getopt_long_only).
// ==============================================================================

#ifndef JOS_JLIBC_GETOPT_H
#define JOS_JLIBC_GETOPT_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. CONSTANTS AND TYPES
// ==============================================================================

// Values for struct option.has_arg.
#define no_argument       0  // Option takes no argument.
#define required_argument 1  // Option requires an argument.
#define optional_argument 2  // Option accepts an optional attached argument.

// Descriptor for a single long option terminated by an all-zero entry.
struct option {
    const char* name;     // Long option name (without leading "--").
    int         has_arg;  // no_argument, required_argument, or optional_argument.
    int*        flag;     // If non-NULL, store val at *flag and return 0.
    int         val;      // Value returned or written to *flag on match.
};


// ==============================================================================
// 1. PARSER STATE GLOBALS
// ==============================================================================

// Points to the argument text of the current option (or NULL if none).
extern char* optarg;

// Index in argv of the next element to be processed (initialized to 1).
extern int   optind;

// If non-zero (default 1), print diagnostics for unrecognized/missing options.
extern int   opterr;

// Holds the unrecognized or argument-missing option character on '?' / ':'.
extern int   optopt;


// ==============================================================================
// 2. OPTION PARSING ROUTINES
// ==============================================================================

// Parses short options described by optstring from argv[0..argc-1].
// Returns the option character, '?' on error, ':' on missing argument (when
// optstring starts with ':'), or -1 when parsing completes.
int getopt(int argc, char* const argv[], const char* optstring);

// Parses short options and GNU-style "--long" options defined in longopts.
// When longindex is non-NULL, stores the matched index inside longopts.
int getopt_long(int argc, char* const argv[], const char* optstring,
                const struct option* longopts, int* longindex);

// Variant of getopt_long() that also treats single-dash "-long" arguments as
// long options before falling back to short option parsing.
int getopt_long_only(int argc, char* const argv[], const char* optstring,
                     const struct option* longopts, int* longindex);

#ifdef __cplusplus
}
#endif

#endif