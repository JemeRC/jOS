// File: ./jLibC/src/spawn/spawn.c
// ==============================================================================
// jLibC POSIX Spawn Implementation
// ==============================================================================

#include <spawn.h>
#include <errno.h>
#include <internal/errno_internal.h>
#include <internal/syscalls.h>
#include <paths.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define _JLIBC_SPAWN_ALL_FLAGS ( \
    POSIX_SPAWN_RESETIDS      |  \
    POSIX_SPAWN_SETPGROUP     |  \
    POSIX_SPAWN_SETSIGDEF     |  \
    POSIX_SPAWN_SETSIGMASK    |  \
    POSIX_SPAWN_SETSCHEDPARAM |  \
    POSIX_SPAWN_SETSCHEDULER  |  \
    POSIX_SPAWN_USEVFORK      |  \
    POSIX_SPAWN_SETSID           \
)

static int spawn_err_to_errno(long rc) {
    int saved = errno;
    (void)__jlibc_fail(rc);
    int err = errno;
    errno = saved;
    return err;
}

typedef enum {
    SPAWN_ACT_OPEN  = 1,
    SPAWN_ACT_CLOSE = 2,
    SPAWN_ACT_DUP2  = 3
} spawn_action_kind_t;

struct _jlibc_spawn_action {
    struct _jlibc_spawn_action* next;
    spawn_action_kind_t         kind;
    int                         fd;
    int                         newfd;
    int                         oflag;
    mode_t                      mode;
    char*                       path;
};

static void append_action(posix_spawn_file_actions_t* fa,
                          struct _jlibc_spawn_action* node) {
    node->next = NULL;
    if (fa->__tail != NULL) {
        fa->__tail->next = node;
    } else {
        fa->__head = node;
    }
    fa->__tail = node;
}

static int validate_spawn_options(const posix_spawn_file_actions_t* file_actions,
                                  const posix_spawnattr_t* attrp) {
    if (attrp != NULL && attrp->__flags != 0) {
        return ENOSYS;
    }
    if (file_actions != NULL && file_actions->__head != NULL) {
        // jOS SYS_SPAWN does not accept file-descriptor actions yet; fail
        // explicitly rather than silently ignoring redirections.
        return ENOSYS;
    }
    return 0;
}

// ==============================================================================
// SPAWN ATTRIBUTES
// ==============================================================================

int posix_spawnattr_init(posix_spawnattr_t* attr) {
    if (attr == NULL) {
        return EINVAL;
    }
    attr->__flags = 0;
    attr->__pgrp = 0;
    return 0;
}

int posix_spawnattr_destroy(posix_spawnattr_t* attr) {
    if (attr == NULL) {
        return EINVAL;
    }
    attr->__flags = 0;
    attr->__pgrp = 0;
    return 0;
}

int posix_spawnattr_getflags(const posix_spawnattr_t* restrict attr,
                             short* restrict flags) {
    if (attr == NULL || flags == NULL) {
        return EINVAL;
    }
    *flags = attr->__flags;
    return 0;
}

int posix_spawnattr_setflags(posix_spawnattr_t* attr, short flags) {
    if (attr == NULL || (flags & ~_JLIBC_SPAWN_ALL_FLAGS) != 0) {
        return EINVAL;
    }
    attr->__flags = flags;
    return 0;
}

int posix_spawnattr_getpgroup(const posix_spawnattr_t* restrict attr,
                              pid_t* restrict pgroup) {
    if (attr == NULL || pgroup == NULL) {
        return EINVAL;
    }
    *pgroup = attr->__pgrp;
    return 0;
}

int posix_spawnattr_setpgroup(posix_spawnattr_t* attr, pid_t pgroup) {
    if (attr == NULL) {
        return EINVAL;
    }
    attr->__pgrp = pgroup;
    return 0;
}

// ==============================================================================
// FILE ACTIONS
// ==============================================================================

int posix_spawn_file_actions_init(posix_spawn_file_actions_t* file_actions) {
    if (file_actions == NULL) {
        return EINVAL;
    }
    file_actions->__head = NULL;
    file_actions->__tail = NULL;
    return 0;
}

int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t* file_actions) {
    if (file_actions == NULL) {
        return EINVAL;
    }
    struct _jlibc_spawn_action* cur = file_actions->__head;
    while (cur != NULL) {
        struct _jlibc_spawn_action* next = cur->next;
        free(cur->path);
        free(cur);
        cur = next;
    }
    file_actions->__head = NULL;
    file_actions->__tail = NULL;
    return 0;
}

int posix_spawn_file_actions_addopen(
    posix_spawn_file_actions_t* restrict file_actions,
    int fd,
    const char* restrict path,
    int oflag,
    mode_t mode) {
    if (file_actions == NULL || path == NULL) {
        return EINVAL;
    }
    if (fd < 0) {
        return EBADF;
    }

    size_t len = strlen(path) + 1U;
    char* copy = (char*)malloc(len);
    if (copy == NULL) {
        return ENOMEM;
    }
    memcpy(copy, path, len);

    struct _jlibc_spawn_action* node =
        (struct _jlibc_spawn_action*)malloc(sizeof(*node));
    if (node == NULL) {
        free(copy);
        return ENOMEM;
    }
    node->kind = SPAWN_ACT_OPEN;
    node->fd = fd;
    node->newfd = -1;
    node->oflag = oflag;
    node->mode = mode;
    node->path = copy;
    append_action(file_actions, node);
    return 0;
}

int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t* file_actions,
                                      int fd) {
    if (file_actions == NULL) {
        return EINVAL;
    }
    if (fd < 0) {
        return EBADF;
    }

    struct _jlibc_spawn_action* node =
        (struct _jlibc_spawn_action*)malloc(sizeof(*node));
    if (node == NULL) {
        return ENOMEM;
    }
    node->kind = SPAWN_ACT_CLOSE;
    node->fd = fd;
    node->newfd = -1;
    node->oflag = 0;
    node->mode = 0;
    node->path = NULL;
    append_action(file_actions, node);
    return 0;
}

int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t* file_actions,
                                     int fd,
                                     int newfd) {
    if (file_actions == NULL) {
        return EINVAL;
    }
    if (fd < 0 || newfd < 0) {
        return EBADF;
    }

    struct _jlibc_spawn_action* node =
        (struct _jlibc_spawn_action*)malloc(sizeof(*node));
    if (node == NULL) {
        return ENOMEM;
    }
    node->kind = SPAWN_ACT_DUP2;
    node->fd = fd;
    node->newfd = newfd;
    node->oflag = 0;
    node->mode = 0;
    node->path = NULL;
    append_action(file_actions, node);
    return 0;
}

// ==============================================================================
// SPAWN ENTRY POINTS
// ==============================================================================

int posix_spawn(pid_t* restrict pid,
                const char* restrict path,
                const posix_spawn_file_actions_t* file_actions,
                const posix_spawnattr_t* restrict attrp,
                char* const argv[restrict],
                char* const envp[restrict]) {

    if (path == NULL || argv == NULL) {
        return EINVAL;
    }
    if (path[0] == '\0') {
        return ENOENT;
    }
    if (envp != NULL) return ENOSYS; // SYS_SPAWN can only inherit the environment.
    int opt_err = validate_spawn_options(file_actions, attrp);
    if (opt_err != 0) {
        return opt_err;
    }

    long rc = sys_spawn(path, (const char* const*)argv);
    if (rc < 0) {
        return spawn_err_to_errno(rc);
    }
    if (pid != NULL) {
        *pid = (pid_t)rc;
    }
    return 0;
}

static int try_spawn_candidate(const char* dir,
                               size_t dir_len,
                               const char* file,
                               size_t file_len,
                               pid_t* pid,
                               const posix_spawn_file_actions_t* file_actions,
                               const posix_spawnattr_t* attrp,
                               char* const argv[],
                               char* const envp[]) {
    if (dir_len == 0U) {
        dir = ".";
        dir_len = 1U;
    }
    size_t need_slash = (dir[dir_len - 1U] != '/') ? 1U : 0U;
    if (file_len > SIZE_MAX - 2U ||
        dir_len > SIZE_MAX - file_len - need_slash - 1U) {
        return ENAMETOOLONG;
    }

    size_t total = dir_len + need_slash + file_len + 1U;
    char* full = (char*)malloc(total);
    if (full == NULL) {
        return ENOMEM;
    }
    memcpy(full, dir, dir_len);
    size_t off = dir_len;
    if (need_slash != 0U) {
        full[off++] = '/';
    }
    memcpy(full + off, file, file_len);
    full[off + file_len] = '\0';

    struct stat st;
    int rc;
    if (stat(full, &st) == 0) {
        if (S_ISREG(st.st_mode)) {
            rc = posix_spawn(pid, full, file_actions, attrp, argv, envp);
        } else {
            rc = EACCES;
        }
    } else {
        rc = errno;
    }

    free(full);
    return rc;
}

int posix_spawnp(pid_t* restrict pid,
                 const char* restrict file,
                 const posix_spawn_file_actions_t* file_actions,
                 const posix_spawnattr_t* restrict attrp,
                 char* const argv[restrict],
                 char* const envp[restrict]) {
    if (file == NULL || argv == NULL) {
        return EINVAL;
    }
    if (file[0] == '\0') {
        return ENOENT;
    }
    if (envp != NULL) return ENOSYS; // SYS_SPAWN can only inherit the environment.
    int opt_err = validate_spawn_options(file_actions, attrp);
    if (opt_err != 0) {
        return opt_err;
    }
    if (strchr(file, '/') != NULL) {
        return posix_spawn(pid, file, file_actions, attrp, argv, envp);
    }

    int saved_errno = errno;
    const char* path_env = getenv("PATH");
    if (path_env == NULL) {
        path_env = _PATH_DEFPATH;
    }

    size_t file_len = strlen(file);
    int last_err = ENOENT;
    const char* p = path_env;
    for (;;) {
        const char* colon = strchr(p, ':');
        size_t dir_len = (colon != NULL) ? (size_t)(colon - p) : strlen(p);
        int rc = try_spawn_candidate(p, dir_len, file, file_len,
                                     pid, file_actions, attrp, argv, envp);
        if (rc == 0) {
            errno = saved_errno;
            return 0;
        }
        if (rc != ENOENT && rc != ENOTDIR) {
            if (rc == EACCES) {
                last_err = EACCES;
            } else {
                errno = saved_errno;
                return rc;
            }
        }
        if (colon == NULL) {
            break;
        }
        p = colon + 1;
    }

    errno = saved_errno;
    return last_err;
}
