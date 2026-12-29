// Metadata exposed by the current jOS VFS.
#ifndef JOS_JLIBC_SYS_STAT_H
#define JOS_JLIBC_SYS_STAT_H

#include <fcntl.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint64_t ino_t;

struct stat {
    ino_t  st_ino;
    mode_t st_mode;
    off_t  st_size;
};

#define S_IFMT   0170000U
#define S_IFREG  0100000U
#define S_IFDIR  0040000U
#define S_IFIFO  0010000U
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
#define S_IFCHR  0020000U
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)

int stat(const char* path, struct stat* out);
int fstat(int fd, struct stat* out);
// The VFS currently ignores the requested permission bits.
int mkdir(const char* path, mode_t mode);

#ifdef __cplusplus
}
#endif
#endif
