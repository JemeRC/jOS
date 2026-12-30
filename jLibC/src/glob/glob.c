// File: ./jLibC/src/glob/glob.c
// ==============================================================================
// jLibC Pathname Expansion Implementation
// ==============================================================================

#include <glob.h>
#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
    glob_t* pglob;
    size_t  offs;
    size_t  cap;
    int     flags;
    int   (*errfunc)(const char*, int);
} glob_ctx_t;

static void sift_down(char** arr, size_t root, size_t n) {
    while (root < n / 2U) {
        size_t child = root * 2U + 1U;
        if (child + 1U < n && strcmp(arr[child], arr[child + 1U]) < 0) {
            child++;
        }
        if (strcmp(arr[root], arr[child]) >= 0) {
            break;
        }
        char* tmp = arr[root];
        arr[root] = arr[child];
        arr[child] = tmp;
        root = child;
    }
}

static void sort_strings(char** arr, size_t n) {
    if (n < 2U) {
        return;
    }
    for (size_t i = n / 2U; i > 0U; i--) {
        sift_down(arr, i - 1U, n);
    }
    for (size_t end = n; end > 1U; end--) {
        char* tmp = arr[0];
        arr[0] = arr[end - 1U];
        arr[end - 1U] = tmp;
        sift_down(arr, 0U, end - 1U);
    }
}

static bool has_closed_bracket(const char* p, const char* end, bool noescape) {
    if (p < end && (*p == '!' || *p == '^')) {
        p++;
    }
    if (p < end && *p == ']') {
        p++;
    }
    while (p < end) {
        if (*p == ']') {
            return true;
        }
        if (!noescape && *p == '\\') {
            p++;
            if (p == end) {
                return false;
            }
        } else if (*p == '[' && p + 1 < end && p[1] == ':') {
            const char* c = p + 2;
            while (c + 1 < end) {
                if (c[0] == ':' && c[1] == ']') {
                    p = c + 2;
                    goto next_iter;
                }
                c++;
            }
        }
        p++;
    next_iter:
        ;
    }
    return false;
}

static bool has_magic(const char* seg, size_t len, bool noescape) {
    const char* end = seg + len;
    for (const char* p = seg; p < end; p++) {
        if (!noescape && *p == '\\') {
            if (p + 1 < end) {
                p++;
            }
            continue;
        }
        if (*p == '*' || *p == '?') {
            return true;
        }
        if (*p == '[' && has_closed_bracket(p + 1, end, noescape)) {
            return true;
        }
    }
    return false;
}

static char* dup_range(const char* src, size_t len) {
    if (len == SIZE_MAX) {
        return NULL;
    }
    char* out = (char*)malloc(len + 1U);
    if (out == NULL) {
        return NULL;
    }
    if (len > 0U) {
        memcpy(out, src, len);
    }
    out[len] = '\0';
    return out;
}

static char* unescape_range(const char* src, size_t len, bool noescape) {
    if (len == SIZE_MAX) {
        return NULL;
    }
    char* out = (char*)malloc(len + 1U);
    if (out == NULL) {
        return NULL;
    }
    size_t w = 0U;
    for (size_t i = 0U; i < len; i++) {
        if (!noescape && src[i] == '\\' && i + 1U < len) {
            i++;
        }
        out[w++] = src[i];
    }
    out[w] = '\0';
    return out;
}

static char* join_path(const char* prefix, const char* name, bool add_slash) {
    size_t plen = strlen(prefix);
    size_t nlen = strlen(name);
    size_t sep  = (plen > 0U && prefix[plen - 1U] != '/') ? 1U : 0U;
    size_t tail = (add_slash && (nlen == 0U || name[nlen - 1U] != '/')) ? 1U : 0U;

    if (plen > SIZE_MAX - 1U ||
        nlen > SIZE_MAX - 1U - plen ||
        sep + tail > SIZE_MAX - 1U - plen - nlen) {
        return NULL;
    }

    size_t total = plen + sep + nlen + tail + 1U;
    char* out = (char*)malloc(total);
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
    if (tail != 0U) {
        out[off++] = '/';
    }
    out[off] = '\0';
    return out;
}

// Takes ownership of path and frees it on allocation failure.
static int append_match(glob_ctx_t* ctx, char* path) {
    glob_t* g = ctx->pglob;
    bool was_null = (g->gl_pathv == NULL);

    if (g->gl_pathc >= ctx->cap) {
        size_t grow = (ctx->cap < 8U) ? 8U : ctx->cap;
        if (grow > SIZE_MAX - ctx->cap) {
            free(path);
            return GLOB_NOSPACE;
        }
        size_t new_cap = ctx->cap + grow;
        if (ctx->offs > SIZE_MAX - 1U ||
            new_cap > SIZE_MAX - 1U - ctx->offs ||
            (ctx->offs + new_cap + 1U) > SIZE_MAX / sizeof(char*)) {
            free(path);
            return GLOB_NOSPACE;
        }
        size_t total_slots = ctx->offs + new_cap + 1U;
        char** nv = (char**)realloc(g->gl_pathv, total_slots * sizeof(char*));
        if (nv == NULL) {
            free(path);
            return GLOB_NOSPACE;
        }
        if (was_null) {
            for (size_t i = 0U; i < ctx->offs; i++) {
                nv[i] = NULL;
            }
        }
        g->gl_pathv = nv;
        ctx->cap = new_cap;
    }

    g->gl_pathv[ctx->offs + g->gl_pathc] = path;
    g->gl_pathc++;
    g->gl_pathv[ctx->offs + g->gl_pathc] = NULL;
    return 0;
}

static int handle_dir_error(glob_ctx_t* ctx, const char* path, int err) {
    if (ctx->errfunc != NULL && ctx->errfunc(path, err) != 0) {
        return GLOB_ABORTED;
    }
    if (err == ENOMEM) return GLOB_NOSPACE;
    if (err == EMFILE || err == ENFILE || (ctx->flags & GLOB_ERR) != 0) {
        return GLOB_ABORTED;
    }
    return 0;
}

static int glob_walk(glob_ctx_t* ctx, const char* prefix, const char* pat) {
    const char* slash = strchr(pat, '/');
    size_t seg_len = (slash != NULL) ? (size_t)(slash - pat) : strlen(pat);

    const char* next_pat = NULL;
    bool has_slash = false;
    if (slash != NULL) {
        has_slash = true;
        next_pat = slash;
        while (*next_pat == '/') {
            next_pat++;
        }
    }

    bool is_last     = (!has_slash || *next_pat == '\0');
    bool must_be_dir = has_slash;
    bool trail_slash = (has_slash && *next_pat == '\0');
    bool noescape    = (ctx->flags & GLOB_NOESCAPE) != 0;

    if (!has_magic(pat, seg_len, noescape)) {
        char* lit = unescape_range(pat, seg_len, noescape);
        if (lit == NULL) {
            return GLOB_NOSPACE;
        }
        char* cand = join_path(prefix, lit, false);
        free(lit);
        if (cand == NULL) {
            return GLOB_NOSPACE;
        }

        struct stat st;
        if (stat(cand, &st) != 0) {
            int err = errno;
            int rc = (err == ENOENT || err == ENOTDIR) ? 0
                   : handle_dir_error(ctx, cand, err);
            free(cand);
            return rc;
        }
        bool is_dir = S_ISDIR(st.st_mode);
        if (must_be_dir && !is_dir) {
            free(cand);
            return 0;
        }

        if (!is_last) {
            int rc = glob_walk(ctx, cand, next_pat);
            free(cand);
            return rc;
        }

        if (trail_slash || ((ctx->flags & GLOB_MARK) != 0 && is_dir)) {
            char* marked = join_path("", cand, true);
            free(cand);
            if (marked == NULL) {
                return GLOB_NOSPACE;
            }
            return append_match(ctx, marked);
        }
        return append_match(ctx, cand);
    }

    const char* dir_path = (prefix[0] != '\0') ? prefix : ".";
    DIR* dp = opendir(dir_path);
    if (dp == NULL) {
        return handle_dir_error(ctx, dir_path, errno);
    }

    char* seg_pat = dup_range(pat, seg_len);
    if (seg_pat == NULL) {
        closedir(dp);
        return GLOB_NOSPACE;
    }

    int fnm_flags = FNM_PATHNAME;
    if ((ctx->flags & GLOB_PERIOD) == 0) {
        fnm_flags |= FNM_PERIOD;
    }
    if (noescape) {
        fnm_flags |= FNM_NOESCAPE;
    }

    int rc = 0;
    for (;;) {
        errno = 0;
        struct dirent* ent = readdir(dp);
        if (ent == NULL) {
            if (errno != 0) {
                int r_err = errno;
                closedir(dp);
                free(seg_pat);
                return handle_dir_error(ctx, dir_path, r_err);
            }
            break;
        }

        if (fnmatch(seg_pat, ent->d_name, fnm_flags) != 0) {
            continue;
        }

        bool need_dir_info = (!is_last || must_be_dir ||
                              ((ctx->flags & GLOB_MARK) != 0));
        bool is_dir = false;
        char* cand = join_path(prefix, ent->d_name, false);
        if (cand == NULL) {
            rc = GLOB_NOSPACE;
            break;
        }

        if (need_dir_info) {
            if (ent->d_type == DT_DIR) {
                is_dir = true;
            } else if (ent->d_type == DT_UNKNOWN) {
                struct stat st;
                if (stat(cand, &st) == 0 && S_ISDIR(st.st_mode)) {
                    is_dir = true;
                }
            }
        }

        if (!is_last) {
            if (is_dir) {
                rc = glob_walk(ctx, cand, next_pat);
            }
            free(cand);
            if (rc != 0) {
                break;
            }
            continue;
        }

        if (must_be_dir && !is_dir) {
            free(cand);
            continue;
        }

        if (trail_slash || ((ctx->flags & GLOB_MARK) != 0 && is_dir)) {
            char* marked = join_path("", cand, true);
            free(cand);
            if (marked == NULL) {
                rc = GLOB_NOSPACE;
                break;
            }
            rc = append_match(ctx, marked);
        } else {
            rc = append_match(ctx, cand);
        }
        if (rc != 0) {
            break;
        }
    }

    closedir(dp);
    free(seg_pat);
    return rc;
}

int glob(const char* restrict pattern,
         int flags,
         int (*errfunc)(const char* epath, int eerrno),
         glob_t* restrict pglob) {
    if (pattern == NULL || pglob == NULL) {
        return GLOB_ABORTED;
    }

    int saved_errno = errno;
    if ((flags & GLOB_DOOFFS) == 0) {
        pglob->gl_offs = 0U;
    }
    if ((flags & GLOB_APPEND) == 0) {
        pglob->gl_pathc = 0U;
        pglob->gl_pathv = NULL;
    }

    glob_ctx_t ctx = {
        .pglob   = pglob,
        .offs    = (flags & GLOB_DOOFFS) != 0 ? pglob->gl_offs : 0U,
        .cap     = pglob->gl_pathc,
        .flags   = flags,
        .errfunc = errfunc
    };

    size_t start_count = pglob->gl_pathc;
    int rc = 0;

    if (pattern[0] == '\0') {
        if ((flags & GLOB_NOCHECK) != 0) {
            char* copy = dup_range("", 0U);
            rc = (copy != NULL) ? append_match(&ctx, copy) : GLOB_NOSPACE;
            errno = saved_errno;
            return rc;
        }
        errno = saved_errno;
        return GLOB_NOMATCH;
    }

    if (pattern[0] == '/') {
        const char* rest = pattern;
        while (*rest == '/') {
            rest++;
        }
        if (*rest == '\0') {
            struct stat st;
            if (stat("/", &st) == 0) {
                char* copy = dup_range(pattern, (size_t)(rest - pattern));
                rc = (copy != NULL) ? append_match(&ctx, copy) : GLOB_NOSPACE;
                errno = saved_errno;
                return rc;
            }
        } else {
            rc = glob_walk(&ctx, "/", rest);
        }
    } else {
        rc = glob_walk(&ctx, "", pattern);
    }

    if (rc != 0) {
        errno = saved_errno;
        return rc;
    }

    size_t added = pglob->gl_pathc - start_count;
    if (added == 0U) {
        if ((flags & GLOB_NOCHECK) != 0) {
            char* copy = dup_range(pattern, strlen(pattern));
            rc = (copy != NULL) ? append_match(&ctx, copy) : GLOB_NOSPACE;
            errno = saved_errno;
            return rc;
        }
        errno = saved_errno;
        return GLOB_NOMATCH;
    }

    if ((flags & GLOB_NOSORT) == 0 && added > 1U) {
        sort_strings(pglob->gl_pathv + ctx.offs + start_count, added);
    }

    errno = saved_errno;
    return 0;
}

void globfree(glob_t* pglob) {
    if (pglob == NULL || pglob->gl_pathv == NULL) {
        return;
    }
    for (size_t i = 0U; i < pglob->gl_pathc; i++) {
        free(pglob->gl_pathv[pglob->gl_offs + i]);
    }
    free(pglob->gl_pathv);
    pglob->gl_pathv = NULL;
    pglob->gl_pathc = 0U;
}
