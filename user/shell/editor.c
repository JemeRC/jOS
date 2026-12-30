// File: ./user/shell/editor.c
// Line editing over the same byte stream for UART and PS/2 input.
#include "sh.h"
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char history[SH_HISTORY][SH_LINE_MAX];
static size_t saved;
static size_t head;

static char* past(size_t depth) {
    return history[(head + SH_HISTORY - depth) % SH_HISTORY];
}

void sh_history(void) {
    for (size_t i = saved; i > 0U; i--) {
        (void)sh_put_u64((uint64_t)(saved - i + 1U));
        (void)sh_puts("  ");
        (void)sh_puts(past(i));
        (void)sh_puts("\n");
    }
}

static int prompt(void) {
    return sh_puts("jOS:") < 0 || sh_puts(sh_cwd) < 0 || sh_puts("$ ") < 0;
}

static void back(size_t n) {
    while (n--) (void)sh_puts("\b");
}

typedef struct {
    char* text;
    size_t len;
    size_t pos;
} Line;

// Repaint only the changed suffix. Ordinary typing at the end echoes one byte.
static void paint(Line* l, size_t from, size_t old_len, size_t pos) {
    back(l->pos - from);
    (void)sh_write_all(STDOUT_FILENO, l->text + from, l->len - from);
    for (size_t i = l->len; i < old_len; i++) (void)sh_puts(" ");
    back((old_len > l->len ? old_len : l->len) - pos);
    l->pos = pos;
}

static void insert(Line* l, const char* text, size_t n) {
    if (!n || n >= SH_LINE_MAX - l->len) return;
    size_t old_len = l->len;
    memmove(l->text + l->pos + n, l->text + l->pos, l->len - l->pos + 1U);
    memcpy(l->text + l->pos, text, n);
    l->len += n;
    paint(l, l->pos, old_len, l->pos + n);
}

static void erase(Line* l, size_t i) {
    if (i >= l->len) return;
    memmove(l->text + i, l->text + i + 1U, l->len - i);
    l->len--;
    paint(l, i, l->len + 1U, i);
}

typedef struct {
    const char* prefix;
    size_t length;
    size_t count;
    char common[SYS_NAME_MAX + 1U];
    int directory;
} Matches;

static void candidate(Matches* m, const char* name, int directory) {
    for (size_t i = 0U; i < m->length; i++) {
        if (!name[i] || name[i] != m->prefix[i]) return;
    }
    if (!m->count) {
        (void)sh_copy(m->common, sizeof(m->common), name);
        m->directory = directory;
    } else {
        if (m->count == 1U) {
            (void)sh_puts("\n");
            (void)sh_puts(m->common);
        }
        (void)sh_puts("  ");
        (void)sh_puts(name);
        size_t i = 0U;
        while (m->common[i] && m->common[i] == name[i]) i++;
        m->common[i] = '\0';
    }
    m->count++;
}

static int entry_kind(const char* dir, const char* name, int* is_dir, int* is_reg) {
    size_t dlen = strlen(dir);
    size_t nlen = strlen(name);
    int need_slash = (dlen > 0U && dir[dlen - 1U] != '/');
    char full[SYS_PATH_MAX];
    if (dlen + (size_t)need_slash + nlen + 1U > sizeof(full)) return -1;

    memcpy(full, dir, dlen);
    size_t pos = dlen;
    if (need_slash) full[pos++] = '/';
    memcpy(full + pos, name, nlen + 1U);

    struct stat st;
    if (stat(full, &st) < 0) return -1;
    *is_dir = S_ISDIR(st.st_mode);
    *is_reg = S_ISREG(st.st_mode);
    return 0;
}

static void scan_dir(Matches* m, const char* dir, int commands) {
    DIR* d = opendir(dir);
    if (!d) return;
    struct dirent* entry;
    while ((entry = readdir(d)) != NULL) {
        int is_dir = 0;
        int is_reg = 0;
        if (entry_kind(dir, entry->d_name, &is_dir, &is_reg) < 0) continue;
        if (!commands || is_reg) candidate(m, entry->d_name, is_dir);
    }
    (void)closedir(d);
}

static void complete(Line* l) {
    if (l->pos != l->len) return;
    size_t start = l->pos;
    while (start && !sh_separator(l->text[start - 1U])) start--;
    size_t before = start;
    while (before && l->text[before - 1U] == ' ') before--;
    char previous = before ? l->text[before - 1U] : '\0';
    int command = !before || previous == ';' || previous == '&' || previous == '|';
    size_t base = l->pos;
    while (base > start && l->text[base - 1U] != '/') base--;

    Matches m;
    m.prefix = l->text + base;
    m.length = l->pos - base;
    m.count = 0U;
    char dir[SYS_PATH_MAX];
    if (command && base == start) {
        for (size_t i = 0U; sh_builtins[i]; i++) candidate(&m, sh_builtins[i], 0);
        const char* path = sh_var("PATH");
        while (sh_path_dir(&path, dir)) scan_dir(&m, dir, 1);
    } else {
        size_t n = base - start;
        if (n >= sizeof(dir)) return;
        memcpy(dir, l->text + start, n);
        dir[n] = '\0';
        scan_dir(&m, n ? dir : ".", command);
    }
    if (!m.count) return;
    if (m.count > 1U) {
        (void)sh_puts("\n");
        (void)prompt();
        (void)sh_puts(l->text);
    }

    char suffix[SYS_NAME_MAX * 2U + 2U];
    size_t n = 0U;
    for (size_t i = m.length; m.common[i]; i++) {
        char c = m.common[i];
        if (c == ' ' || c == '\\' || c == '"' || c == '\'' || c == '$' ||
            c == ';' || c == '&' || c == '|' || c == '<' || c == '>')
            suffix[n++] = '\\';
        suffix[n++] = c;
    }
    if (m.count == 1U) suffix[n++] = m.directory ? '/' : ' ';
    insert(l, suffix, n);
}

enum { KEY_UP = 256, KEY_DOWN, KEY_RIGHT, KEY_LEFT, KEY_HOME, KEY_END, KEY_DELETE };

static int read_key(void) {
    static int after_cr, escape;
    for (;;) {
        uint8_t ch;
        ssize_t n;
        do {
            n = read(STDIN_FILENO, &ch, 1U);
        } while (n < 0 && errno == EINTR);
        if (n <= 0) return n < 0 ? -2 : -1;

        int skip = after_cr && ch == '\n';
        after_cr = (ch == '\r');
        if (skip) continue;
        if (ch == 27) {
            escape = 1;
            continue;
        }
        if (escape == 1 && (ch == '[' || ch == 'O')) {
            escape = 2;
            continue;
        }
        if (escape >= 2 && ch >= '0' && ch <= '9') {
            escape = (ch == '3') ? 3 : 4;
            continue;
        }
        int state = escape;
        escape = 0;
        if (state >= 2 && ch >= ' ') {
            if (ch == 'A') return KEY_UP;
            if (ch == 'B') return KEY_DOWN;
            if (ch == 'C') return KEY_RIGHT;
            if (ch == 'D') return KEY_LEFT;
            if (ch == 'H') return KEY_HOME;
            if (ch == 'F') return KEY_END;
            if (ch == '~' && state == 3) return KEY_DELETE;
            continue;
        }
        return ch;
    }
}

int sh_read_line(char* line) {
    Line l = { line, 0U, 0U };
    char draft[SH_LINE_MAX];
    size_t depth = 0U;
    int overflow = 0;
    line[0] = '\0';
    if (prompt()) return LINE_ERROR;

    for (;;) {
        int key = read_key();
        if (key == -2) return LINE_ERROR;
        if (key == -1 || (key == 4 && !l.len)) return LINE_EOF;
        if (key == 3) {
            (void)sh_puts("^C\n");
            return LINE_CANCEL;
        }
        if (key == '\r' || key == '\n') {
            if (sh_puts("\n") < 0) return LINE_ERROR;
            if (overflow) return LINE_OVERFLOW;
            if (l.len && (!saved || strcmp(line, past(1U)) != 0)) {
                (void)sh_copy(history[head], SH_LINE_MAX, line);
                head = (head + 1U) % SH_HISTORY;
                if (saved < SH_HISTORY) saved++;
            }
            return LINE_OK;
        }
        if (overflow) continue;
        if (key == KEY_UP || key == KEY_DOWN) {
            if (key == KEY_UP && depth < saved) {
                if (!depth) (void)sh_copy(draft, sizeof(draft), line);
                depth++;
            } else if (key == KEY_DOWN && depth) {
                depth--;
            } else {
                continue;
            }
            size_t old_len = l.len;
            (void)sh_copy(line, SH_LINE_MAX, depth ? past(depth) : draft);
            l.len = strlen(line);
            paint(&l, 0U, old_len, l.len);
        } else if (key == KEY_LEFT || key == KEY_HOME || key == 1) {
            size_t n = (key == KEY_LEFT && l.pos) ? 1U : l.pos;
            back(n);
            l.pos -= n;
        } else if (key == KEY_RIGHT || key == KEY_END || key == 5) {
            size_t n = (key == KEY_RIGHT && l.pos < l.len) ? 1U : l.len - l.pos;
            (void)sh_write_all(STDOUT_FILENO, line + l.pos, n);
            l.pos += n;
        } else if (key == '\b' || key == 127) {
            if (l.pos) erase(&l, l.pos - 1U);
        } else if (key == KEY_DELETE || key == 4) {
            erase(&l, l.pos);
        } else if (key == 21) {
            size_t old_len = l.len;
            line[0] = '\0';
            l.len = 0U;
            paint(&l, 0U, old_len, 0U);
        } else if (key == '\t') {
            complete(&l);
        } else if (key >= 32 && key <= 126) {
            char c = (char)key;
            if (l.len + 1U >= SH_LINE_MAX) overflow = 1;
            else insert(&l, &c, 1U);
        }
    }
}