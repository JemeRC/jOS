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

// Formatted I/O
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

// assert.h
// __jlibc_assert_fail is already prefixed internally and does not collide with glibc.

// dirent.h
#define opendir       j_opendir
#define fdopendir     j_fdopendir
#define readdir       j_readdir
#define closedir      j_closedir
#define rewinddir     j_rewinddir
#define telldir       j_telldir
#define seekdir       j_seekdir
#define dirfd         j_dirfd

// getopt.h
#define optarg           j_optarg
#define optind           j_optind
#define opterr           j_opterr
#define optopt           j_optopt
#define getopt           j_getopt
#define getopt_long      j_getopt_long
#define getopt_long_only j_getopt_long_only

// inttypes.h
#define imaxabs       j_imaxabs
#define imaxdiv       j_imaxdiv
#define strtoimax     j_strtoimax
#define strtoumax     j_strtoumax
#define wcstoimax     j_wcstoimax
#define wcstoumax     j_wcstoumax

// libgen.h
#define basename      j_basename
#define dirname       j_dirname

// The host supplies only the syscall boundary. All library modules run.
#define JOS_SYSCALL_DISPATCH j_test_syscall
#define open          j_open
#define creat         j_creat
#define fcntl         j_fcntl
#define read          j_read
#define write         j_write
#define close         j_close
#define lseek         j_lseek
#define unlink        j_unlink
#define rmdir         j_rmdir
#define truncate      j_truncate
#define ftruncate     j_ftruncate
#define fsync         j_fsync
#define dup           j_dup
#define dup2          j_dup2
#define pipe          j_pipe
#define isatty        j_isatty
#define access        j_access
#define getcwd        j_getcwd
#define chdir         j_chdir
#define _exit         j__exit
#define getpid        j_getpid
#define getppid       j_getppid
#define fork          j_fork
#define execv         j_execv
#define execve        j_execve
#define execvp        j_execvp
#define sleep         j_sleep
#define usleep        j_usleep
#define sbrk          j_sbrk
#define brk           j_brk
#define stat          j_stat
#define fstat         j_fstat
#define mkdir         j_mkdir
#define exit          j_exit
#define atexit        j_atexit
#define _Exit         j__Exit
#define abort         j_abort
#define getenv        j_getenv
#define setenv        j_setenv
#define unsetenv      j_unsetenv
#define system        j_system
#define fopen         j_fopen
#define freopen       j_freopen
#define fclose        j_fclose
#define fflush        j_fflush
#define setbuf        j_setbuf
#define setvbuf       j_setvbuf
#define remove        j_remove
#define rename        j_rename
#define tmpnam        j_tmpnam
#define tmpfile       j_tmpfile
#define fileno        j_fileno
#define fdopen        j_fdopen
#define getc          j_getc
#define getchar       j_getchar
#define fgets         j_fgets
#define fputc         j_fputc
#define putc          j_putc
#define putchar       j_putchar
#define fputs         j_fputs
#define puts          j_puts
#define fread         j_fread
#define fseeko        j_fseeko
#define ftello        j_ftello
#define fseek         j_fseek
#define ftell         j_ftell
#define rewind        j_rewind
#define fgetpos       j_fgetpos
#define fsetpos       j_fsetpos
#define clearerr      j_clearerr
#define feof          j_feof
#define ferror        j_ferror
#define perror        j_perror

// strings.h
#define strcasecmp    j_strcasecmp
#define strncasecmp   j_strncasecmp
#define ffs           j_ffs
#define ffsl          j_ffsl
#define ffsll         j_ffsll

// locale.h
#define setlocale     j_setlocale
#define localeconv    j_localeconv

// sys/utsname.h
#define uname         j_uname

// err.h
#define warn          j_warn
#define vwarn         j_vwarn
#define warnx         j_warnx
#define vwarnx        j_vwarnx
#define err           j_err
#define verr          j_verr
#define errx          j_errx
#define verrx         j_verrx

// setjmp.h
#define setjmp           j_setjmp
#define longjmp          j_longjmp

// fenv.h
#define feclearexcept    j_feclearexcept
#define fegetexceptflag  j_fegetexceptflag
#define feraiseexcept    j_feraiseexcept
#define fesetexceptflag  j_fesetexceptflag
#define fetestexcept     j_fetestexcept
#define fegetround       j_fegetround
#define fesetround       j_fesetround
#define fegetenv         j_fegetenv
#define feholdexcept     j_feholdexcept
#define fesetenv         j_fesetenv
#define feupdateenv      j_feupdateenv

// sys/wait.h
#define wait                              j_wait
#define waitpid                           j_waitpid

// spawn.h
#define posix_spawn                       j_posix_spawn
#define posix_spawnp                      j_posix_spawnp
#define posix_spawnattr_init              j_posix_spawnattr_init
#define posix_spawnattr_destroy           j_posix_spawnattr_destroy
#define posix_spawnattr_getflags          j_posix_spawnattr_getflags
#define posix_spawnattr_setflags          j_posix_spawnattr_setflags
#define posix_spawnattr_getpgroup         j_posix_spawnattr_getpgroup
#define posix_spawnattr_setpgroup         j_posix_spawnattr_setpgroup
#define posix_spawn_file_actions_init     j_posix_spawn_file_actions_init
#define posix_spawn_file_actions_destroy  j_posix_spawn_file_actions_destroy
#define posix_spawn_file_actions_addopen  j_posix_spawn_file_actions_addopen
#define posix_spawn_file_actions_addclose j_posix_spawn_file_actions_addclose
#define posix_spawn_file_actions_adddup2  j_posix_spawn_file_actions_adddup2

// sys/uio.h
#define readv                             j_readv
#define writev                            j_writev

// fnmatch.h
#define fnmatch   j_fnmatch

// glob.h
#define glob      j_glob
#define globfree  j_globfree

// ftw.h
#define ftw       j_ftw
#define nftw      j_nftw

// search.h
#define lfind     j_lfind
#define lsearch   j_lsearch
#define tsearch   j_tsearch
#define tfind     j_tfind
#define tdelete   j_tdelete
#define twalk     j_twalk
#define tdestroy  j_tdestroy
#define hcreate   j_hcreate
#define hsearch   j_hsearch
#define hdestroy  j_hdestroy
#define insque    j_insque
#define remque    j_remque

#endif