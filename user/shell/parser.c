// File: ./user/shell/parser.c
// Split one command at a time so "cd /bin; echo $PWD" expands after cd.
#include "sh.h"
#include <ctype.h>
#include <string.h>
#include <unistd.h>

static SysEnvVar env[SYS_ENV_MAX];

void sh_env_refresh(void) {
    for (uint32_t i = 0U; i < SYS_ENV_MAX; i++) {
        if (sys_env_get(i, &env[i]) < 0) env[i].name[0] = '\0';
    }
}

const char* sh_var(const char* key) {
    if (strcmp(key, "PWD") == 0) return sh_cwd;
    if (strcmp(key, "OLDPWD") == 0) return sh_oldpwd;
    for (uint32_t i = 0U; i < SYS_ENV_MAX; i++) {
        if (env[i].name[0] && strcmp(key, env[i].name) == 0) return env[i].value;
    }
    return NULL;
}

int sh_path_dir(const char** cursor, char* out) {
    const char* p = *cursor;
    if (!p) return 0;
    size_t n = 0U;
    while (*p && *p != ':') {
        if (n + 1U >= SYS_PATH_MAX) return 0;
        out[n++] = *p++;
    }
    if (!n) out[n++] = '.';
    out[n] = '\0';
    *cursor = *p ? p + 1 : NULL;
    return 1;
}

static int append(char* word, size_t* length, const char* text) {
    if (text) {
        while (*text) {
            if (*length + 1U >= SYS_ARG_MAX) return 0;
            word[(*length)++] = *text++;
        }
    }
    return 1;
}

static int expand(const char** cursor, char* word, size_t* length) {
    const char* p = *cursor;
    if (*p == '?' || *p == '$') {
        long number = (*p == '?') ? sh_status : (long)getpid();
        char digits[24];
        size_t i = sizeof(digits);
        digits[--i] = '\0';
        uint64_t n = number < 0 ? 0ULL - (uint64_t)number : (uint64_t)number;
        do {
            digits[--i] = (char)('0' + n % 10U);
            n /= 10U;
        } while (n);
        if (number < 0) digits[--i] = '-';
        *cursor = p + 1;
        return append(word, length, digits + i);
    }

    char key[SYS_ENV_NAME];
    size_t n = 0U;
    while (isalpha((unsigned char)*p) || *p == '_' ||
           (n && isdigit((unsigned char)*p))) {
        if (n + 1U >= sizeof(key)) return 0;
        key[n++] = *p++;
    }
    key[n] = '\0';
    *cursor = p;
    return append(word, length, n ? sh_var(key) : "$");
}

static int syntax(const char* reason) {
    (void)sh_puts("sh: ");
    (void)sh_puts(reason);
    (void)sh_puts("\n");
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
    cmd->input[0] = cmd->output[0] = '\0';

    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == ';' || *p == '&' || *p == '|') break;

        char* word;
        int redirect = (*p == '<' || *p == '>');
        if (redirect) {
            char op = *p++;
            word = (op == '<') ? cmd->input : cmd->output;
            if (*word) return syntax("duplicate redirection");
            if (op == '>' && *p == '>') {
                cmd->append = 1;
                p++;
            }
            while (*p == ' ' || *p == '\t') p++;
            if (sh_separator(*p)) return syntax("missing redirection target");
        } else {
            if ((uint32_t)cmd->argc >= SYS_ARGC_MAX) return syntax("too many arguments");
            word = cmd->words[cmd->argc];
            cmd->argv[cmd->argc++] = word;
        }

        size_t n = 0U;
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
                if (n + 1U >= SYS_ARG_MAX) return syntax("argument too long");
                word[n++] = c;
            }
        }
        if (quote) return syntax("unclosed quote");
        word[n] = '\0';
        if (redirect && !n) return syntax("empty redirection target");
    }

    if (!cmd->argc && (*cmd->input || *cmd->output)) return syntax("missing command");
    cmd->argv[cmd->argc] = NULL;
    if (*p) {
        if (!cmd->argc || (*p == '&' && p[1] == '&')) return syntax("unexpected separator");
        cmd->pipe_next = (*p == '|');
        cmd->background = (*p++ == '&');
    }
    *next = p;
    return cmd->argc;
}