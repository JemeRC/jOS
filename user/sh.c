// File: ./user/sh.c
// Interactive shell, job table and noninteractive command entry points.
#include "shell/sh.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

char sh_cwd[SYS_PATH_MAX];
char sh_oldpwd[SYS_PATH_MAX];
int sh_status;

static struct {
    int pid;
    char name[SYS_ARG_MAX];
} jobs[SH_JOBS];

int sh_write_all(int fd, const void* buf, size_t len) {
    const char* p = (const char*)buf;
    size_t off = 0U;
    while (off < len) {
        ssize_t n = write(fd, p + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        off += (size_t)n;
    }
    return 0;
}

int sh_puts(const char* text) {
    return sh_write_all(STDOUT_FILENO, text, strlen(text));
}

int sh_put_u64(uint64_t value) {
    char buf[20];
    size_t pos = sizeof(buf);
    do {
        buf[--pos] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U);
    return sh_write_all(STDOUT_FILENO, buf + pos, sizeof(buf) - pos);
}

int sh_decode_status(int raw) {
    if (WIFEXITED(raw)) return WEXITSTATUS(raw);
    if (WIFSIGNALED(raw)) return 128 + WTERMSIG(raw);
    return raw;
}

int sh_copy(char* dst, size_t capacity, const char* src) {
    if (capacity == 0U) return 0;
    size_t len = strlen(src);
    if (len >= capacity) return 0;
    memcpy(dst, src, len + 1U);
    return 1;
}

void sh_print_number(long value) {
    if (value < 0) (void)sh_puts("-");
    (void)sh_put_u64(value < 0 ? 0ULL - (uint64_t)value : (uint64_t)value);
}

static void diagnostic(const char* text) {
    (void)sh_write_all(STDERR_FILENO, text, strlen(text));
}

static int report_error(const char* cmd, const char* path, const char* msg) {
    diagnostic(cmd);
    diagnostic(": ");
    if (path) {
        diagnostic(path);
        diagnostic(": ");
    }
    diagnostic(msg);
    diagnostic("\n");
    return 1;
}

int sh_errno(const char* cmd, const char* path, int err) {
    const char* msg;
    switch (err) {
        case ENOENT:       msg = "not found"; break;
        case EEXIST:       msg = "already exists"; break;
        case ENOTDIR:      msg = "not a directory"; break;
        case EISDIR:       msg = "is a directory"; break;
        case EACCES:       msg = "access denied"; break;
        case EBUSY:        msg = "resource busy"; break;
        case ENOTEMPTY:    msg = "directory not empty"; break;
        case ENAMETOOLONG: msg = "name too long"; break;
        case ENOMEM:       msg = "out of memory"; break;
        case EINVAL:       msg = "invalid argument or executable"; break;
        case EMFILE:       msg = "too many open files"; break;
        case EPIPE:        msg = "broken pipe"; break;
        default:           msg = "I/O error"; break;
    }
    return report_error(cmd, path, msg);
}

int sh_error(const char* cmd, const char* path, long err) {
    const char* msg;
    switch (err) {
        case SYS_ERR_NOENT:       msg = "not found"; break;
        case SYS_ERR_EXIST:       msg = "already exists"; break;
        case SYS_ERR_NOTDIR:      msg = "not a directory"; break;
        case SYS_ERR_ISDIR:       msg = "is a directory"; break;
        case SYS_ERR_ACCESS:      msg = "access denied"; break;
        case SYS_ERR_BUSY:        msg = "resource busy"; break;
        case SYS_ERR_NOTEMPTY:    msg = "directory not empty"; break;
        case SYS_ERR_NAMETOOLONG: msg = "name too long"; break;
        case SYS_ERR_NOMEM:       msg = "out of memory"; break;
        case SYS_ERR_INVAL:       msg = "invalid argument or executable"; break;
        case SYS_ERR_MFILE:       msg = "too many open files"; break;
        case SYS_ERR_ARCH:        msg = "executable architecture mismatch"; break;
        case SYS_ERR_ABI:         msg = "Linux mode requires ELF64"; break;
        case SYS_ERR_DARWIN:      msg = "Mach-O requires a Darwin runtime"; break;
        case SYS_ERR_INSTALLER:   msg = "Windows Installer database, installation unavailable"; break;
        case SYS_ERR_WINRT:       msg = "unsupported Windows image or import"; break;
        case SYS_ERR_PIPE:        msg = "broken pipe"; break;
        default:                  msg = "I/O error"; break;
    }
    return report_error(cmd, path, msg);
}

static void job_label(size_t i) {
    (void)sh_puts("[");
    sh_print_number(jobs[i].pid);
    (void)sh_puts("] ");
    (void)sh_puts(jobs[i].name);
}

static int collect(size_t i, int block) {
    int raw = 0;
    pid_t result;
    do {
        result = waitpid((pid_t)jobs[i].pid, &raw, block ? 0 : WNOHANG);
    } while (block && result < 0 && errno == EINTR);
    if (result == 0) return 0;
    job_label(i);
    jobs[i].pid = 0;
    if (result < 0) return sh_errno("wait", NULL, errno);
    int status = sh_decode_status(raw);
    (void)sh_puts(" done (");
    sh_print_number(status);
    (void)sh_puts(")\n");
    return status;
}

void sh_collect_jobs(void) {
    for (size_t i = 0U; i < SH_JOBS; i++) {
        if (jobs[i].pid) (void)collect(i, 0);
    }
}

int sh_jobs(int argc, char** argv) {
    int list = (strcmp(argv[0], "jobs") == 0);
    int stop = (strcmp(argv[0], "kill") == 0);
    if (list) sh_collect_jobs();
    if (argc > 2 || (stop && argc != 2) || (list && argc != 1))
        return sh_errno(argv[0], NULL, EINVAL);

    int pid = 0;
    if (argc == 2) {
        for (const char* p = argv[1]; *p; p++) {
            unsigned char c = (unsigned char)*p;
            if (!isdigit(c) || pid > (INT_MAX - (c - '0')) / 10)
                return sh_errno(argv[0], argv[1], EINVAL);
            pid = pid * 10 + (c - '0');
        }
        if (pid == 0) return sh_errno(argv[0], argv[1], EINVAL);
    }

    int result = 0;
    for (size_t i = 0U; i < SH_JOBS; i++) {
        if (!jobs[i].pid || (pid && pid != jobs[i].pid)) continue;
        if (list) {
            job_label(i);
            (void)sh_puts(" running\n");
        } else {
            if (stop) {
                long rc = sys_kill(jobs[i].pid);
                if (rc < 0 && rc != SYS_ERR_NOENT) return sh_error("kill", argv[1], rc);
            }
            result = collect(i, 1);
            if (pid) return stop ? 0 : result;
        }
    }
    return pid ? sh_errno(argv[0], argv[1], ENOENT) : result;
}

size_t sh_job_slots(void) {
    size_t slots = 0U;
    for (size_t i = 0U; i < SH_JOBS; i++) {
        if (!jobs[i].pid) slots++;
    }
    return slots;
}

void sh_add_job(int pid, const char* name) {
    for (size_t i = 0U; i < SH_JOBS; i++) {
        if (jobs[i].pid) continue;
        jobs[i].pid = pid;
        (void)sh_copy(jobs[i].name, sizeof(jobs[i].name), name);
        job_label(i);
        (void)sh_puts("\n");
        break;
    }
}

int main(int argc, char** argv) {
    int batch = (argc == 3 && strcmp(argv[1], "-c") == 0);
    int builtin = (argc >= 3 && strcmp(argv[1], "-b") == 0);
    if (argc > 1 && !batch && !builtin) {
        (void)sh_puts("usage: sh [-c command]\n");
        return 2;
    }

    static char line[SH_LINE_MAX];
    static Command stages[SH_STAGES];
    if (!getcwd(sh_cwd, sizeof(sh_cwd))) return 1;
    sh_env_refresh();
    if (!sh_var("HOME")) (void)sys_env_set("HOME", "/");
    if (!sh_var("PATH")) (void)sys_env_set("PATH", "/bin");
    if (!sh_var("USER")) (void)sys_env_set("USER", "jos");
    sh_env_refresh();

    if (builtin) return sh_builtin(argc - 2, argv + 2);
    if (!batch) (void)sh_puts("\njOS user shell (/bin/sh) - type 'help' for commands.\n");

    for (;;) {
        sh_collect_jobs();
        int result = batch ? LINE_OK : sh_read_line(line);
        if (result == LINE_EOF) break;
        if (result == LINE_ERROR) {
            (void)sh_puts("sh: console I/O failed\n");
            return 1;
        }
        if (result == LINE_OVERFLOW) {
            (void)sh_puts("sh: line too long\n");
            sh_status = 2;
            continue;
        }
        if (result == LINE_CANCEL) {
            sh_status = 130;
            continue;
        }

        const char* next = batch ? argv[2] : line;
        while (*next) {
            // Parse the entire pipeline before opening or truncating any file.
            size_t count = 0U;
            do {
                if (count == SH_STAGES) {
                    diagnostic("sh: too many pipeline stages\n");
                    sh_status = 2;
                    goto next_line;
                }
                int n = sh_parse(&next, &stages[count]);
                if (n <= 0) {
                    if (n == 0 && count > 0U) diagnostic("sh: missing pipeline command\n");
                    if (n < 0 || count > 0U) sh_status = 2;
                    goto next_line;
                }
                count++;
            } while (stages[count - 1U].pipe_next);

            Command* first = &stages[0];
            if (count == 1U && first->argc == 1 && !first->background &&
                strcmp(first->argv[0], "exit") == 0 &&
                !*first->input && !*first->output) {
                goto leave;
            }
            sh_status = sh_pipeline(stages, count);
            if (sh_status == 130) break;
        }
next_line:
        if (batch) break;
    }

leave:
    // A shell session owns its jobs. Avoid output racing the recovery console.
    for (size_t i = 0U; i < SH_JOBS; i++) {
        if (jobs[i].pid) (void)sys_kill(jobs[i].pid);
    }
    for (size_t i = 0U; i < SH_JOBS; i++) {
        if (jobs[i].pid) (void)collect(i, 1);
    }
    return batch ? sh_status : 0;
}