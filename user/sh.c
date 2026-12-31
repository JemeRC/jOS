// Interactive shell, job table and noninteractive command entry points.
#include "shell/sh.h"

char sh_cwd[SYS_PATH_MAX];
char sh_oldpwd[SYS_PATH_MAX];
int sh_status;

static struct {
    int pid;
    char name[SYS_ARG_MAX];
} jobs[SH_JOBS];

int sh_copy(char* dst, UINT32 capacity, const char* src) {
    UINT32 i = 0;
    while (src[i]) {
        if (i + 1U >= capacity) return 0;
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
    return 1;
}

void sh_print_number(long value) {
    if (value < 0) u_puts("-");
    u_put_u64(value < 0 ? 0ULL - (UINT64)value : (UINT64)value);
}

static void diagnostic(const char* text) {
    u_write_all(SYS_FD_STDERR, text, u_strlen(text));
}

int sh_error(const char* cmd, const char* path, long err) {
    diagnostic(cmd);
    diagnostic(": ");
    if (path) {
        diagnostic(path);
        diagnostic(": ");
    }
    switch (err) {
        case SYS_ERR_NOENT: diagnostic("not found"); break;
        case SYS_ERR_EXIST: diagnostic("already exists"); break;
        case SYS_ERR_NOTDIR: diagnostic("not a directory"); break;
        case SYS_ERR_ISDIR: diagnostic("is a directory"); break;
        case SYS_ERR_ACCESS: diagnostic("access denied"); break;
        case SYS_ERR_BUSY: diagnostic("resource busy"); break;
        case SYS_ERR_NOTEMPTY: diagnostic("directory not empty"); break;
        case SYS_ERR_NAMETOOLONG: diagnostic("name too long"); break;
        case SYS_ERR_NOSPC: diagnostic("no space left on device"); break;
        case SYS_ERR_FBIG: diagnostic("file too large"); break;
        case SYS_ERR_NOMEM: diagnostic("out of memory"); break;
        case SYS_ERR_INVAL: diagnostic("invalid argument or executable"); break;
        case SYS_ERR_MFILE: diagnostic("too many open files"); break;
        case SYS_ERR_ARCH: diagnostic("executable architecture mismatch"); break;
        case SYS_ERR_ABI: diagnostic("Linux mode requires ELF64"); break;
        case SYS_ERR_ANDROID: diagnostic("Android runtime unavailable"); break;
        case SYS_ERR_IOS: diagnostic("iOS runtime unavailable"); break;
        case SYS_ERR_DARWIN: diagnostic("Mach-O requires a Darwin runtime"); break;
        case SYS_ERR_INSTALLER: diagnostic("Windows Installer database, installation unavailable"); break;
        case SYS_ERR_WINRT: diagnostic("unsupported Windows image or import"); break;
        case SYS_ERR_PIPE: diagnostic("broken pipe"); break;
        default: diagnostic("I/O error");
    }
    diagnostic("\n");
    return 1;
}

static void job_label(UINT32 i) {
    u_puts("[");
    sh_print_number(jobs[i].pid);
    u_puts("] ");
    u_puts(jobs[i].name);
}

static int collect(UINT32 i, int block) {
    int status;
    long result = sys_wait_flags(jobs[i].pid, &status, block ? 0 : SYS_WAIT_NOHANG);
    if (!result) return 0;
    job_label(i);
    jobs[i].pid = 0;
    if (result < 0) return sh_error("wait", 0, result);
    u_puts(" done (");
    sh_print_number(status);
    u_puts(")\n");
    return status;
}

void sh_collect_jobs(void) {
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (jobs[i].pid) collect(i, 0);
    }
}

int sh_jobs(int argc, char** argv) {
    int list = !u_strcmp(argv[0], "jobs");
    int stop = !u_strcmp(argv[0], "kill");
    if (list) sh_collect_jobs();
    if (argc > 2 || (stop && argc != 2) || (list && argc != 1))
        return sh_error(argv[0], 0, SYS_ERR_INVAL);
    long pid = 0;
    if (argc == 2) {
        for (const char* p = argv[1]; *p; p++) {
            if (*p < '0' || *p > '9' || (pid = pid * 10 + *p - '0') > 0x7FFFFFFFL)
                return sh_error(argv[0], argv[1], SYS_ERR_INVAL);
        }
        if (!pid) return sh_error(argv[0], argv[1], SYS_ERR_INVAL);
    }
    int result = 0;
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (!jobs[i].pid || (pid && pid != jobs[i].pid)) continue;
        if (list) {
            job_label(i);
            u_puts(" running\n");
        } else {
            if (stop) {
                long rc = sys_kill(jobs[i].pid);
                if (rc < 0 && rc != SYS_ERR_NOENT) return sh_error("kill", argv[1], rc);
            }
            result = collect(i, 1);
            if (pid) return stop ? 0 : result;
        }
    }
    return pid ? sh_error(argv[0], argv[1], SYS_ERR_NOENT) : result;
}

UINT32 sh_job_slots(void) {
    UINT32 slots = 0;
    for (UINT32 i = 0; i < SH_JOBS; i++) if (!jobs[i].pid) slots++;
    return slots;
}

void sh_add_job(int pid, const char* name) {
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (jobs[i].pid) continue;
        jobs[i].pid = pid;
        sh_copy(jobs[i].name, sizeof(jobs[i].name), name);
        job_label(i);
        u_puts("\n");
        break;
    }
}

int main(int argc, char** argv) {
    int batch = argc == 3 && !u_strcmp(argv[1], "-c");
    int builtin = argc >= 3 && !u_strcmp(argv[1], "-b");
    if (argc > 1 && !batch && !builtin) {
        u_puts("usage: sh [-c command]\n");
        return 2;
    }
    static char line[SH_LINE_MAX];
    static Command stages[SH_STAGES];
    if (sys_getcwd(sh_cwd, sizeof(sh_cwd)) < 0) return 1;
    sh_env_refresh();
    if (!sh_var("HOME")) {
        SysFsInfo info;
        const char* home = "/";
        for (UINT64 i = 0; sys_call6(SYS_FSINFO,i,(UINT64)&info,0,0,0,0) == 1; ++i) {
            if (!u_strcmp(info.path,"/home")) {
                home = "/home";
                break;
            }
        }
        sys_env_set("HOME",home);
    }
    if (!sh_var("PATH")) sys_env_set("PATH", "/bin");
    if (!sh_var("USER")) sys_env_set("USER", "jos");
    sh_env_refresh();
    if (builtin) return sh_builtin(argc - 2, argv + 2);
    if (!batch) u_puts("\njOS user shell (/bin/sh) - type 'help' for commands.\n");
    for (;;) {
        sh_collect_jobs();
        int result = batch ? LINE_OK : sh_read_line(line);
        if (result == LINE_EOF) break;
        if (result == LINE_ERROR) {
            u_puts("sh: console I/O failed\n");
            return 1;
        }
        if (result == LINE_OVERFLOW) {
            u_puts("sh: line too long\n");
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
            UINT32 count = 0;
            do {
                if (count == SH_STAGES) {
                    diagnostic("sh: too many pipeline stages\n");
                    sh_status = 2;
                    goto next_line;
                }
                int n = sh_parse(&next, &stages[count]);
                if (n <= 0) {
                    if (!n && count) diagnostic("sh: missing pipeline command\n");
                    if (n < 0 || count) sh_status = 2;
                    goto next_line;
                }
                count++;
            } while (stages[count - 1].pipe_next);
            Command* first = &stages[0];
            if (count == 1 && first->argc == 1 && !first->background &&
                !u_strcmp(first->argv[0], "exit") && !*first->input && !*first->output)
                goto leave;
            sh_status = sh_pipeline(stages, count);
            if (sh_status == 130) break;
        }
next_line:
        if (batch) break;
    }
leave:
    // A shell session owns its jobs. Avoid output racing the recovery console.
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (jobs[i].pid) sys_kill(jobs[i].pid);
    }
    for (UINT32 i = 0; i < SH_JOBS; i++) {
        if (jobs[i].pid) collect(i, 1);
    }
    return batch ? sh_status : 0;
}
