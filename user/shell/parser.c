// Split one command at a time so "cd /bin; echo $PWD" expands after cd.
#include "sh.h"

static SysEnvVar env[SYS_ENV_MAX];

void sh_env_refresh(void) {
    for (UINT32 i = 0; i < SYS_ENV_MAX; i++) {
        if (sys_env_get(i, &env[i]) < 0) env[i].name[0] = 0;
    }
}

const char* sh_var(const char* key) {
    if (!u_strcmp(key, "PWD")) return sh_cwd;
    if (!u_strcmp(key, "OLDPWD")) return sh_oldpwd;
    for (UINT32 i = 0; i < SYS_ENV_MAX; i++) {
        if (env[i].name[0] && !u_strcmp(key, env[i].name)) return env[i].value;
    }
    return 0;
}

int sh_path_dir(const char** cursor, char* out) {
    const char* p = *cursor;
    if (!p) return 0;
    UINT32 n = 0;
    while (*p && *p != ':') out[n++] = *p++;
    if (!n) out[n++] = '.';
    out[n] = 0;
    *cursor = *p ? p + 1 : 0;
    return 1;
}

static int append(char* word, UINT32* length, const char* text) {
    if (text) {
        while (*text) {
            if (*length + 1 >= SYS_ARG_MAX) return 0;
            word[(*length)++] = *text++;
        }
    }
    return 1;
}

static int expand(const char** cursor, char* word, UINT32* length) {
    const char* p = *cursor;
    if (*p == '?' || *p == '$') {
        long number = *p == '?' ? sh_status : sys_getpid();
        char digits[24];
        UINT32 i = sizeof(digits);
        digits[--i] = 0;
        UINT64 n = number < 0 ? 0ULL - (UINT64)number : (UINT64)number;
        do {
            digits[--i] = (char)('0' + n % 10);
            n /= 10;
        } while (n);
        if (number < 0) digits[--i] = '-';
        *cursor = p + 1;
        return append(word, length, digits + i);
    }
    char key[SYS_ENV_NAME];
    UINT32 n = 0;
    while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
           *p == '_' || (*p >= '0' && *p <= '9' && n)) {
        if (n + 1 >= sizeof(key)) return 0;
        key[n++] = *p++;
    }
    key[n] = 0;
    *cursor = p;
    return append(word, length, n ? sh_var(key) : "$");
}

static int syntax(const char* reason) {
    u_puts("sh: ");
    u_puts(reason);
    u_puts("\n");
    return -1;
}

int sh_separator(char c) {
    return !c || c == ' ' || c == '\t' || c == ';' || c == '&' ||
           c == '|' || c == '<' || c == '>';
}

int sh_parse(const char** next, Command* cmd) {
    const char* p = *next;
    cmd->argc = 0;
    cmd->background = cmd->pipe_next = cmd->append = 0;
    cmd->input[0] = cmd->output[0] = 0;

    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == ';' || *p == '&' || *p == '|') break;

        char* word;
        int redirect = *p == '<' || *p == '>';
        if (redirect) {
            char op = *p++;
            word = op == '<' ? cmd->input : cmd->output;
            if (*word) return syntax("duplicate redirection");
            if (op == '>' && *p == '>') {
                cmd->append = 1;
                p++;
            }
            while (*p == ' ' || *p == '\t') p++;
            if (sh_separator(*p)) return syntax("missing redirection target");
        } else {
            if ((UINT32)cmd->argc >= SYS_ARGC_MAX) return syntax("too many arguments");
            word = cmd->words[cmd->argc];
            cmd->argv[cmd->argc++] = word;
        }
        UINT32 n = 0;
        char quote = 0;
        if (*p == '~' && (sh_separator(p[1]) || p[1] == '/')) {
            if (!append(word, &n, sh_var("HOME"))) return syntax("argument too long");
            p++;
        }
        while (*p) {
            char c = *p;
            if (!quote && sh_separator(c)) break;
            p++;
            if (!quote && (c == '\'' || c == '"')) {
                quote = c;
            } else if (c == quote) {
                quote = 0;
            } else if (c == '$' && quote != '\'') {
                if (!expand(&p, word, &n)) return syntax("expansion too long");
            } else {
                if (c == '\\' && quote != '\'') {
                    if (!*p) return syntax("missing escaped character");
                    c = *p++;
                }
                if (n + 1 >= SYS_ARG_MAX) return syntax("argument too long");
                word[n++] = c;
            }
        }
        if (quote) return syntax("unclosed quote");
        word[n] = 0;
        if (redirect && !n) return syntax("empty redirection target");
    }
    if (!cmd->argc && (*cmd->input || *cmd->output)) return syntax("missing command");
    cmd->argv[cmd->argc] = 0;
    if (*p) {
        if (!cmd->argc || (*p == '&' && p[1] == '&')) return syntax("unexpected separator");
        cmd->pipe_next = *p == '|';
        cmd->background = *p++ == '&';
    }
    *next = p;
    return cmd->argc;
}
