// File: ./jLibC/tests/host_prefix.h
// ==============================================================================
// jLibC Host Unit-Test Symbol Isolation Header
// Target:      Host Linux test builds only (injected via -include)
// Description: Prefixes jLibC public symbols with j_ so pure modules can be
//              linked alongside host glibc, ASan, and UBSan without collisions.
// ==============================================================================

#ifndef JLIBC_HOST_PREFIX_H
#define JLIBC_HOST_PREFIX_H

// ctype.h
#define isalnum       j_isalnum
#define isalpha       j_isalpha
#define isblank       j_isblank
#define iscntrl       j_iscntrl
#define isdigit       j_isdigit
#define isgraph       j_isgraph
#define islower       j_islower
#define isprint       j_isprint
#define ispunct       j_ispunct
#define isspace       j_isspace
#define isupper       j_isupper
#define isxdigit      j_isxdigit
#define tolower       j_tolower
#define toupper       j_toupper
#define isascii       j_isascii
#define toascii       j_toascii

// string.h
#define memcpy        j_memcpy
#define memmove       j_memmove
#define memset        j_memset
#define memcmp        j_memcmp
#define memchr        j_memchr
#define strlen        j_strlen
#define strnlen       j_strnlen
#define strcpy        j_strcpy
#define strncpy       j_strncpy
#define strcat        j_strcat
#define strncat       j_strncat
#define strcmp        j_strcmp
#define strncmp       j_strncmp
#define strcoll       j_strcoll
#define strxfrm       j_strxfrm
#define strchr        j_strchr
#define strrchr       j_strrchr
#define strspn        j_strspn
#define strcspn       j_strcspn
#define strpbrk       j_strpbrk
#define strstr        j_strstr
#define strtok_r      j_strtok_r
#define strtok        j_strtok
#define strerror      j_strerror
#define strerror_r    j_strerror_r
#define strdup        j_strdup
#define strndup       j_strndup

// stdlib.h
#define malloc        j_malloc
#define calloc        j_calloc
#define realloc       j_realloc
#define aligned_alloc j_aligned_alloc
#define free          j_free
#define atoi          j_atoi
#define atol          j_atol
#define atoll         j_atoll
#define strtol        j_strtol
#define strtoul       j_strtoul
#define strtoll       j_strtoll
#define strtoull      j_strtoull
#define abs           j_abs
#define labs          j_labs
#define llabs         j_llabs
#define div           j_div
#define ldiv          j_ldiv
#define lldiv         j_lldiv
#define bsearch       j_bsearch
#define qsort         j_qsort
#define rand          j_rand
#define srand         j_srand

// stdio.h (buffer formatting & stubbed stream hooks)
#define stdin         j_stdin
#define stdout        j_stdout
#define stderr        j_stderr
#define fwrite        j_fwrite
#define fgetc         j_fgetc
#define ungetc        j_ungetc
#define printf        j_printf
#define fprintf       j_fprintf
#define sprintf       j_sprintf
#define snprintf      j_snprintf
#define vprintf       j_vprintf
#define vfprintf      j_vfprintf
#define vsprintf      j_vsprintf
#define vsnprintf     j_vsnprintf
#define scanf         j_scanf
#define fscanf        j_fscanf
#define sscanf        j_sscanf
#define vscanf        j_vscanf
#define vfscanf       j_vfscanf
#define vsscanf       j_vsscanf

#endif