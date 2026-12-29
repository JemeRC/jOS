// File: ./jLibC/include/stdlib.h
// ==============================================================================
// jLibC General Utilities Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares ISO C11/C17 process termination, dynamic allocation,
//              string-to-number conversions, integer arithmetic, search/sort,
//              and pseudo-random generator utilities.
// ==============================================================================

#ifndef JOS_JLIBC_STDLIB_H
#define JOS_JLIBC_STDLIB_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. CONSTANTS, ATTRIBUTES & QUOTIENT TYPES
// ==============================================================================

#ifndef JOS_JLIBC_NORETURN
#if defined(__cplusplus)
    #define JOS_JLIBC_NORETURN [[noreturn]]
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
    #define JOS_JLIBC_NORETURN [[noreturn]]
#else
    #define JOS_JLIBC_NORETURN _Noreturn
#endif
#endif

// Status code indicating successful program termination.
#define EXIT_SUCCESS 0

// Status code indicating abnormal or failing program termination.
#define EXIT_FAILURE 1

// Maximum value returned by rand() (matches 31-bit LCG/PRNG output).
#define RAND_MAX     0x7FFFFFFF

// Maximum byte length of a multibyte character ("C" locale supports 1-byte ASCII).
#define MB_CUR_MAX   1

// Quotient and remainder returned by div().
typedef struct {
    int quot;
    int rem;
} div_t;

// Quotient and remainder returned by ldiv().
typedef struct {
    long quot;
    long rem;
} ldiv_t;

// Quotient and remainder returned by lldiv().
typedef struct {
    long long quot;
    long long rem;
} lldiv_t;


// ==============================================================================
// 1. PROCESS CONTROL & ENVIRONMENT
// ==============================================================================

// Causes abnormal program termination without running atexit() handlers.
JOS_JLIBC_NORETURN void abort(void);

// Runs registered atexit() handlers, flushes/closes stdio streams, then exits.
JOS_JLIBC_NORETURN void exit(int status);

// Terminates the process immediately without running atexit() or flushing stdio.
JOS_JLIBC_NORETURN void _Exit(int status);

// Registers func to be called at normal exit() in LIFO order. Returns 0 on OK.
int atexit(void (*func)(void));

// Values belong to the library. Copy them before changing the environment.
char* getenv(const char* name);
int setenv(const char* name, const char* value, int overwrite);
int unsetenv(const char* name);

// NULL checks for /bin/sh. Otherwise run sh -c and return the raw jOS exit
// status. A command must fit in one argument (127 bytes plus NUL).
int system(const char* command);


// ==============================================================================
// 2. DYNAMIC MEMORY MANAGEMENT
// ==============================================================================
// The default per-process heap arena is 64 KiB (JLIBC_HEAP_ARENA_SIZE).

// Allocates size uninitialized bytes. Returns NULL if allocation fails.
void* malloc(size_t size);

// Allocates and zero-initializes an array of nmemb elements of size bytes.
void* calloc(size_t nmemb, size_t size);

// Resizes the block pointed to by ptr to size bytes (NULL acts as malloc,
// size == 0 frees ptr and may return NULL).
void* realloc(void* ptr, size_t size);

// Allocates size bytes aligned to alignment (must be a power of two; size must
// be a multiple of alignment per ISO C11).
void* aligned_alloc(size_t alignment, size_t size);

// Releases memory previously returned by malloc/calloc/realloc/aligned_alloc.
void free(void* ptr);


// ==============================================================================
// 3. NUMERIC STRING CONVERSIONS
// ==============================================================================

// Parses optional whitespace, sign, and base-10 digits into int (no overflow err).
int atoi(const char* nptr);

// Parses base-10 digits into long (no overflow error reporting).
long atol(const char* nptr);

// Parses base-10 digits into long long (no overflow error reporting).
long long atoll(const char* nptr);

#ifdef JLIBC_ENABLE_FLOAT
// Parses a floating-point number (deferred until user-space FP context is guaranteed).
double atof(const char* nptr);
#endif

// Parses a signed long integer in the given base (0 auto-detects 0x/0/decimal,
// or 2..36). Sets *endptr if non-NULL and sets errno = ERANGE on overflow.
long strtol(const char* restrict nptr, char** restrict endptr, int base);

// Parses an unsigned long integer in base 0 or 2..36; sets errno = ERANGE on overflow.
unsigned long strtoul(const char* restrict nptr, char** restrict endptr, int base);

// Parses a signed long long integer in base 0 or 2..36.
long long strtoll(const char* restrict nptr, char** restrict endptr, int base);

// Parses an unsigned long long integer in base 0 or 2..36.
unsigned long long strtoull(const char* restrict nptr, char** restrict endptr,
                            int base);

#ifdef JLIBC_ENABLE_FLOAT
// Floating-point conversions (deferred until FPU/SSE/NEON context switching lands).
double strtod(const char* restrict nptr, char** restrict endptr);
float strtof(const char* restrict nptr, char** restrict endptr);
long double strtold(const char* restrict nptr, char** restrict endptr);
#endif


// ==============================================================================
// 4. INTEGER ARITHMETIC
// ==============================================================================

// Returns the absolute value of int j.
int abs(int j);

// Returns the absolute value of long j.
long labs(long j);

// Returns the absolute value of long long j.
long long llabs(long long j);

// Computes quotient and remainder of numer / denom in a single call.
div_t div(int numer, int denom);

// Computes long quotient and remainder of numer / denom.
ldiv_t ldiv(long numer, long denom);

// Computes long long quotient and remainder of numer / denom.
lldiv_t lldiv(long long numer, long long denom);


// ==============================================================================
// 5. SEARCHING & SORTING
// ==============================================================================

// Binary-searches a sorted array of nmemb elements of size bytes using compar.
// Returns pointer to a matching element, or NULL if not found.
void* bsearch(const void* key, const void* base, size_t nmemb, size_t size,
              int (*compar)(const void*, const void*));

// Sorts an array of nmemb elements of size bytes in place according to compar.
void qsort(void* base, size_t nmemb, size_t size,
           int (*compar)(const void*, const void*));


// ==============================================================================
// 6. PSEUDO-RANDOM NUMBER GENERATION
// ==============================================================================

// Returns the next pseudo-random integer in [0, RAND_MAX].
int rand(void);

// Seeds the pseudo-random sequence used by rand() (default seed is 1).
void srand(unsigned int seed);

#ifdef __cplusplus
}
#endif

#endif
