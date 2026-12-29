// Line editing over the same byte stream for UART and PS/2 input.
#include "sh.h"

static char history[SH_HISTORY][SH_LINE_MAX];
static UINT32 saved;
static UINT32 head;

static char* past(UINT32 depth) {
    return history[(head + SH_HISTORY - depth) % SH_HISTORY];
}

void sh_history(void) {
    for (UINT32 i = saved; i; i--) {
        u_put_u64(saved - i + 1U);
        u_puts("  ");
        u_puts(past(i));
        u_puts("\n");
    }
}

static int prompt(void) {
    return u_puts("jOS:") < 0 || u_puts(sh_cwd) < 0 || u_puts("$ ") < 0;
}

static void back(UINT32 n) {
    while (n--) u_puts("\b");
}

typedef struct {
    char* text;
    UINT32 len;
    UINT32 pos;
} Line;

// Repaint only the changed suffix. Ordinary typing at the end echoes one byte.
static void paint(Line* l, UINT32 from, UINT32 old_len, UINT32 pos) {
    back(l->pos - from);
    u_write_all(SYS_FD_STDOUT, l->text + from, l->len - from);
    for (UINT32 i = l->len; i < old_len; i++) u_puts(" ");
    back((old_len > l->len ? old_len : l->len) - pos);
    l->pos = pos;
}

static void insert(Line* l, const char* text, UINT32 n) {
    if (!n || n >= SH_LINE_MAX - l->len) return;
    UINT32 old_len = l->len;
    for (UINT32 i = l->len + 1; i > l->pos; i--) l->text[i + n - 1] = l->text[i - 1];
    for (UINT32 i = 0; i < n; i++) l->text[l->pos + i] = text[i];
    l->len += n;
    paint(l, l->pos, old_len, l->pos + n);
}

static void erase(Line* l, UINT32 i) {
    if (i >= l->len) return;
    for (UINT32 j = i; j < l->len; j++) l->text[j] = l->text[j + 1];
    l->len--;
    paint(l, i, l->len + 1, i);
}

typedef struct {
    const char* prefix;
    UINT32 length;
    UINT32 count;
    char common[SYS_NAME_MAX + 1U];
    int directory;
} Matches;

static void candidate(Matches* m, const char* name, int directory) {
    for (UINT32 i = 0; i < m->length; i++) {
        if (!name[i] || name[i] != m->prefix[i]) return;
    }
    if (!m->count) {
        sh_copy(m->common, sizeof(m->common), name);
        m->directory = directory;
    } else {
        if (m->count == 1) {
            u_puts("\n");
            u_puts(m->common);
        }
        u_puts("  ");
        u_puts(name);
        UINT32 i = 0;
        while (m->common[i] && m->common[i] == name[i]) i++;
        m->common[i] = 0;
    }
    m->count++;
}

static void scan_dir(Matches* m, const char* dir, int commands) {
    long fd = sys_open(dir, SYS_O_RDONLY);
    if (fd < 0) return;
    SysDirent entry;
    while (sys_readdir((int)fd, &entry) == 1) {
        if (!commands || entry.type == SYS_NODE_FILE)
            candidate(m, entry.name, entry.type == SYS_NODE_DIR);
    }
    sys_close((int)fd);
}

static void complete(Line* l) {
    if (l->pos != l->len) return;
    UINT32 start = l->pos;
    while (start && l->text[start - 1] != ' ' && l->text[start - 1] != ';' &&
           l->text[start - 1] != '&') start--;
    UINT32 before = start;
    while (before && l->text[before - 1] == ' ') before--;
    int command = !before || l->text[before - 1] == ';' || l->text[before - 1] == '&';
    UINT32 base = l->pos;
    while (base > start && l->text[base - 1] != '/') base--;
    Matches m;
    m.prefix = l->text + base;
    m.length = l->pos - base;
    m.count = 0;
    char dir[SYS_PATH_MAX];
    if (command && base == start) {
        for (UINT32 i = 0; sh_builtins[i]; i++) candidate(&m, sh_builtins[i], 0);
        const char* path = sh_var("PATH");
        while (sh_path_dir(&path, dir)) scan_dir(&m, dir, 1);
    } else {
        UINT32 n = base - start;
        if (n >= sizeof(dir)) return;
        for (UINT32 i = 0; i < n; i++) dir[i] = l->text[start + i];
        dir[n] = 0;
        scan_dir(&m, n ? dir : ".", command);
    }
    if (!m.count) return;
    if (m.count > 1) {
        u_puts("\n");
        prompt();
        u_puts(l->text);
    }
    char suffix[SYS_NAME_MAX * 2U + 2U];
    UINT32 n = 0;
    for (UINT32 i = m.length; m.common[i]; i++) {
        char c = m.common[i];
        if (c == ' ' || c == '\\' || c == '"' || c == '\'' || c == '$' ||
            c == ';' || c == '&' || c == '|' || c == '<' || c == '>')
            suffix[n++] = '\\';
        suffix[n++] = c;
    }
    if (m.count == 1) suffix[n++] = m.directory ? '/' : ' ';
    insert(l, suffix, n);
}

enum { KEY_UP = 256, KEY_DOWN, KEY_RIGHT, KEY_LEFT, KEY_HOME, KEY_END, KEY_DELETE };

static int read_key(void) {
    static int after_cr, escape;
    for (;;) {
        UINT8 ch;
        long n = sys_read(SYS_FD_STDIN, &ch, 1);
        if (n <= 0) return n < 0 ? -2 : -1;
        int skip = after_cr && ch == '\n';
        after_cr = ch == '\r';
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
            escape = ch == '3' ? 3 : 4;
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
    Line l = {line, 0, 0};
    char draft[SH_LINE_MAX];
    UINT32 depth = 0;
    int overflow = 0;
    line[0] = 0;
    if (prompt()) return LINE_ERROR;
    for (;;) {
        int key = read_key();
        if (key == -2) return LINE_ERROR;
        if (key == -1 || (key == 4 && !l.len)) return LINE_EOF;
        if (key == 3) {
            u_puts("^C\n");
            return LINE_CANCEL;
        }
        if (key == '\r' || key == '\n') {
            if (u_puts("\n") < 0) return LINE_ERROR;
            if (overflow) return LINE_OVERFLOW;
            if (l.len && (!saved || u_strcmp(line, past(1)))) {
                sh_copy(history[head], SH_LINE_MAX, line);
                head = (head + 1U) % SH_HISTORY;
                if (saved < SH_HISTORY) saved++;
            }
            return LINE_OK;
        }
        if (overflow) continue;
        if (key == KEY_UP || key == KEY_DOWN) {
            if (key == KEY_UP && depth < saved) {
                if (!depth) sh_copy(draft, sizeof(draft), line);
                depth++;
            } else if (key == KEY_DOWN && depth) depth--;
            else continue;
            UINT32 old_len = l.len;
            sh_copy(line, SH_LINE_MAX, depth ? past(depth) : draft);
            l.len = (UINT32)u_strlen(line);
            paint(&l, 0, old_len, l.len);
        } else if (key == KEY_LEFT || key == KEY_HOME || key == 1) {
            UINT32 n = key == KEY_LEFT && l.pos ? 1 : l.pos;
            back(n);
            l.pos -= n;
        } else if (key == KEY_RIGHT || key == KEY_END || key == 5) {
            UINT32 n = key == KEY_RIGHT && l.pos < l.len ? 1 : l.len - l.pos;
            u_write_all(SYS_FD_STDOUT, line + l.pos, n);
            l.pos += n;
        } else if (key == '\b' || key == 127) {
            if (l.pos) erase(&l, l.pos - 1);
        } else if (key == KEY_DELETE || key == 4) {
            erase(&l, l.pos);
        } else if (key == 21) {
            UINT32 old_len = l.len;
            line[0] = 0;
            l.len = 0;
            paint(&l, 0, old_len, 0);
        } else if (key == '\t') {
            complete(&l);
        } else if (key >= 32 && key <= 126) {
            char c = (char)key;
            if (l.len + 1 >= SH_LINE_MAX) overflow = 1;
            else insert(&l, &c, 1);
        }
    }
}
