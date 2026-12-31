// File: ./jLibC/src/ftw/ftw.c
// ==============================================================================
// jLibC File Tree Walk Implementation
// ==============================================================================

#include <ftw.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    int (*ftw_fn)(const char*, const struct stat*, int);
    int (*nftw_fn)(const char*, const struct stat*, int, struct FTW*);
    bool   is_nftw;
    int    flags;
    char*  orig_cwd;
    ino_t* anc_ino;
    size_t anc_len;
    size_t anc_cap;
} ftw_ctx_t;

static int path_base(const char* path) {
    size_t len = strlen(path);
    while (len > 1U && path[len - 1U] == '/') {
        len--;
    }
    if (len == 1U && path[0] == '/') {
        return 0;
    }
    size_t i = len;
    while (i > 0U && path[i - 1U] != '/') {
        i--;
    }
    return (i > (size_t)INT_MAX) ? INT_MAX : (int)i;
}

static char* dup_str(const char* s) {
    size_t len = strlen(s);
    if (len == SIZE_MAX) {
        return NULL;
    }
    char* copy = (char*)malloc(len + 1U);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, s, len + 1U);
    return copy;
}

static char* join_path(const char* prefix, const char* name) {
    size_t plen = strlen(prefix);
    size_t nlen = strlen(name);
    size_t sep  = (plen > 0U && prefix[plen - 1U] != '/') ? 1U : 0U;

    if (plen > SIZE_MAX - 1U ||
        nlen > SIZE_MAX - 1U - plen ||
        sep > SIZE_MAX - 1U - plen - nlen) {
        return NULL;
    }

    char* out = (char*)malloc(plen + sep + nlen + 1U);
    if (out == NULL) {
        return NULL;
    }
    size_t off = 0U;
    if (plen > 0U) {
        memcpy(out, prefix, plen);
        off += plen;
    }
    if (sep != 0U) {
        out[off++] = '/';
    }
    if (nlen > 0U) {
        memcpy(out + off, name, nlen);
        off += nlen;
    }
    out[off] = '\0';
    return out;
}

static bool is_ancestor(const ftw_ctx_t* ctx, ino_t ino) {
    if (ino == 0) {
        return false;
    }
    for (size_t i = 0U; i < ctx->anc_len; i++) {
        if (ctx->anc_ino[i] == ino) {
            return true;
        }
    }
    return false;
}

static int push_ancestor(ftw_ctx_t* ctx, ino_t ino) {
    if (ctx->anc_len == ctx->anc_cap) {
        size_t new_cap = (ctx->anc_cap < 8U) ? 8U : ctx->anc_cap * 2U;
        if (new_cap < ctx->anc_cap || new_cap > SIZE_MAX / sizeof(ino_t)) {
            errno = ENOMEM;
            return -1;
        }
        ino_t* ni = (ino_t*)realloc(ctx->anc_ino, new_cap * sizeof(ino_t));
        if (ni == NULL) {
            errno = ENOMEM;
            return -1;
        }
        ctx->anc_ino = ni;
        ctx->anc_cap = new_cap;
    }
    ctx->anc_ino[ctx->anc_len++] = ino;
    return 0;
}

static void free_names(char** names, size_t count) {
    if (names == NULL) {
        return;
    }
    for (size_t i = 0U; i < count; i++) {
        free(names[i]);
    }
    free(names);
}

// Returns 0 on success, 1 if opendir() failed (FTW_DNR), or -1 on read/OOM error.
static int read_dir_names(const char* access_path,
                          char*** out_names,
                          size_t* out_count) {
    *out_names = NULL;
    *out_count = 0U;

    DIR* dp = opendir(access_path);
    if (dp == NULL) {
        if (errno == ENOMEM || errno == EMFILE || errno == ENFILE) return -1;
        return 1;
    }

    char** names = NULL;
    size_t count = 0U;
    size_t cap   = 0U;

    for (;;) {
        errno = 0;
        struct dirent* ent = readdir(dp);
        if (ent == NULL) {
            if (errno != 0) {
                int saved = errno;
                closedir(dp);
                free_names(names, count);
                errno = saved;
                return -1;
            }
            break;
        }

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }

        if (count == cap) {
            size_t new_cap = (cap < 8U) ? 8U : cap * 2U;
            if (new_cap < cap || new_cap > SIZE_MAX / sizeof(char*)) {
                closedir(dp);
                free_names(names, count);
                errno = ENOMEM;
                return -1;
            }
            char** nv = (char**)realloc(names, new_cap * sizeof(char*));
            if (nv == NULL) {
                closedir(dp);
                free_names(names, count);
                errno = ENOMEM;
                return -1;
            }
            names = nv;
            cap = new_cap;
        }

        char* copy = dup_str(ent->d_name);
        if (copy == NULL) {
            closedir(dp);
            free_names(names, count);
            errno = ENOMEM;
            return -1;
        }
        names[count++] = copy;
    }

    closedir(dp);
    *out_names = names;
    *out_count = count;
    return 0;
}

static int invoke_cb(const ftw_ctx_t* ctx,
                     const char* path,
                     const struct stat* sb,
                     int typeflag,
                     int level) {
    if (ctx->is_nftw) {
        struct FTW info = {
            .base  = path_base(path),
            .level = level
        };
        return ctx->nftw_fn(path, sb, typeflag, &info);
    }
    return ctx->ftw_fn(path, sb, typeflag);
}

static int ftw_walk(ftw_ctx_t* ctx,
                    const char* path,
                    const char* access_path,
                    int level) {
    struct stat st;
    if (stat(access_path, &st) != 0) {
        if (level == 0 && errno != EACCES) {
            return -1;
        }
        memset(&st, 0, sizeof(st));
        return invoke_cb(ctx, path, &st, FTW_NS, level);
    }

    // jOS struct stat does not expose st_dev/dev_t yet, so FTW_MOUNT is
    // accepted as a single-filesystem no-op and cycle checks track st_ino.
    if (!S_ISDIR(st.st_mode)) {
        int type = FTW_F;
#ifdef S_ISLNK
        if (S_ISLNK(st.st_mode)) {
            type = FTW_SL;
        }
#endif
        return invoke_cb(ctx, path, &st, type, level);
    }

    if (is_ancestor(ctx, st.st_ino)) {
        return 0;
    }

    // Snapshot child names and close DIR* before recursing so at most one
    // directory descriptor is open at any depth (satisfies any fd_limit >= 1).
    char** names = NULL;
    size_t count = 0U;
    int rstat = read_dir_names(access_path, &names, &count);
    if (rstat > 0) {
        return invoke_cb(ctx, path, &st, FTW_DNR, level);
    }
    if (rstat < 0) {
        return -1;
    }

    int rc = 0;
    if ((ctx->flags & FTW_DEPTH) == 0) {
        rc = invoke_cb(ctx, path, &st, FTW_D, level);
        if (rc != 0) {
            free_names(names, count);
            return rc;
        }
    }

    if (push_ancestor(ctx, st.st_ino) != 0) {
        free_names(names, count);
        return -1;
    }

    char* prev_cwd = NULL;
    if ((ctx->flags & FTW_CHDIR) != 0) {
        prev_cwd = getcwd(NULL, 0U);
        if (prev_cwd == NULL || chdir(access_path) != 0) {
            int saved = errno;
            free(prev_cwd);
            ctx->anc_len--;
            free_names(names, count);
            errno = saved;
            return -1;
        }
    }

    for (size_t i = 0U; i < count; i++) {
        char* child_path = join_path(path, names[i]);
        if (child_path == NULL) {
            errno = ENOMEM;
            rc = -1;
            break;
        }
        const char* child_access =
            ((ctx->flags & FTW_CHDIR) != 0) ? names[i] : child_path;
        rc = ftw_walk(ctx, child_path, child_access, level + 1);
        free(child_path);
        if (rc != 0) {
            break;
        }
    }

    if (prev_cwd != NULL) {
        int saved = errno;
        int ch_rc = chdir(prev_cwd);
        free(prev_cwd);
        if (ch_rc != 0 && rc == 0) {
            rc = -1;
        } else if (rc != 0) {
            errno = saved;
        }
    }

    ctx->anc_len--;
    free_names(names, count);

    if (rc != 0) {
        return rc;
    }

    if ((ctx->flags & FTW_DEPTH) != 0) {
        return invoke_cb(ctx, path, &st, FTW_DP, level);
    }
    return 0;
}

int ftw(const char* path,
        int (*fn)(const char* fpath, const struct stat* sb, int typeflag),
        int fd_limit) {
    (void)fd_limit;
    if (path == NULL || fn == NULL) {
        errno = EINVAL;
        return -1;
    }

    ftw_ctx_t ctx = {
        .ftw_fn  = fn,
        .is_nftw = false,
        .flags   = 0
    };
    int rc = ftw_walk(&ctx, path, path, 0);
    free(ctx.anc_ino);
    return rc;
}

int nftw(const char* path,
         int (*fn)(const char* fpath, const struct stat* sb, int typeflag,
                   struct FTW* ftwbuf),
         int fd_limit,
         int flags) {
    (void)fd_limit;
    const int known = FTW_PHYS | FTW_MOUNT | FTW_CHDIR | FTW_DEPTH;
    if (path == NULL || fn == NULL || (flags & ~known) != 0) {
        errno = EINVAL;
        return -1;
    }

    ftw_ctx_t ctx = {
        .nftw_fn = fn,
        .is_nftw = true,
        .flags   = flags
    };

    if ((flags & FTW_CHDIR) != 0) {
        ctx.orig_cwd = getcwd(NULL, 0U);
        if (ctx.orig_cwd == NULL) {
            return -1;
        }
    }

    int rc = ftw_walk(&ctx, path, path, 0);
    int saved = errno;

    if (ctx.orig_cwd != NULL) {
        if (chdir(ctx.orig_cwd) != 0 && rc == 0) {
            saved = errno;
            rc = -1;
        }
        free(ctx.orig_cwd);
    }

    free(ctx.anc_ino);
    if (rc < 0) {
        errno = saved;
    }
    return rc;
}
