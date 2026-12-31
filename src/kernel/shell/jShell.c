// File: ./src/kernel/shell/jShell.c
// ==============================================================================
// jOS Interactive Kernel Shell (jShell) Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Blocking line-oriented diagnostic shell running as a preempted
//              kernel thread. Handles CRLF terminals cleanly, backspace editing,
//              whitespace tokenization, and built-in inspection commands.
// ==============================================================================

#include <arch/capabilities.h>
#include <shell/jShell.h>
#include <drivers/input.h>
#include <drivers/fb.h>
#include <arch/cpu.h>
#include <arch/time.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/kheap.h>
#include <sched/task.h>
#include <lib/console.h>
#include <lib/kprintf.h>
#include <lib/klog.h>
#include <drivers/core/device.h>
#include <fs/vfs.h>
#include <exec/exec.h>
#include <lib/string.h>
#include <lib/panic.h>


#define KSH_LINE_MAX 128U
#define KSH_MAX_ARGS 16U

static int parse_u64(const char* s, UINT64* out) {
    if (!s || *s == '\0' || !out) return 0;

    UINT64 val = 0ULL;
    while (*s != '\0') {
        if (*s < '0' || *s > '9') return 0;
        UINT64 digit = (UINT64)(*s - '0');
        if (val > (0xFFFFFFFFFFFFFFFFULL - digit) / 10ULL) return 0;
        val = (val * 10ULL) + digit;
        s++;
    }
    *out = val;
    return 1;
}

static UINT32 tokenize(char* line, char* argv[], UINT32 max_args) {
    UINT32 argc = 0U;
    char*  p    = line;

    while (*p != '\0' && argc < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;

        argv[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') p++;
        if (*p != '\0') {
            *p++ = '\0';
        }
    }
    return argc;
}

#if JOS_DEBUG
static void demo_worker(void* arg) {
    UINT64 id = (UINT64)(unsigned long)arg;
    for (int step = 1; step <= 3; step++) {
        task_sleep_ms(300ULL + (id * 50ULL));
        kprintf("[worker %llu] beat %d/3 at %llu ms\n",
                (unsigned long long)id,
                step,
                (unsigned long long)time_get_ms());
    }
}

#endif

static void cmd_help(void) {
    kprintf("jOS jShell commands:\n");
    kprintf("  help          Show this command list\n");
    kprintf("  usershell     Start /bin/sh with an embedded fallback\n");
    kprintf("  run CMD ...   Run a user program by name or absolute path\n");
    kprintf("  cpuinfo       Show CPU capabilities and active FP context\n");
    kprintf("  df            List disk mounts and free space\n");
    kprintf("  mount [-r] /dev/partition /directory\n");
    kprintf("  sync          Flush mounted filesystems\n");
    kprintf("  umount /dir   Detach a disk volume\n");
    kprintf("  devices       Show registered devices and bound drivers\n");
    kprintf("  dmesg [level] Show logs from debug, info, warn, error or fatal\n");
    kprintf("  uname         Show kernel architecture\n");
    kprintf("  echo <text>   Print text back to the console\n");
    kprintf("  uptime        Show monotonic uptime, ticks, and timer freq\n");
    kprintf("  mem           Dump PMM physical memory stats\n");
    kprintf("  heap          Dump KHeap stats and run kheap_validate()\n");
    kprintf("  vmm           Dump active VMM layout and root table\n");
    kprintf("  ps            List active kernel tasks and switch counts\n");
    kprintf("  reap          Reclaim stacks of DEAD tasks\n");
    kprintf("  sleep <ms>    Sleep the shell task for <ms> milliseconds\n");
    kprintf("  input         Show input ring-buffer drop counter\n");
#if JOS_DEBUG
    kprintf("  spawn [n]     Launch n (1..8) background demo tasks\n");
    kprintf("  panic [msg]   Trigger a deliberate kernel panic\n");
#endif
}

// The recovery shell needs to flush and detach volumes even when the user
// shell has exited. Use absolute paths independently of the failed task.
static void recovery_storage(UINT32 argc, char* argv[]) {
    const char* cmd = argv[0];
    int rc;
    if (!strcmp(cmd,"df") || (!strcmp(cmd,"mount") && argc == 1)) {
        SysFsInfo info;
        UINT32 i = 0;
        while (vfs_fsinfo(i,&info) == 1) {
            kprintf("/dev/%s %s %s %llu KiB free of %llu KiB on %s\n",
                    info.device, sys_fs_name(info.kind), info.read_only ? "ro" : "rw",
                    (unsigned long long)(info.free_bytes/1024),
                    (unsigned long long)(info.bytes/1024), info.path);
            ++i;
        }
        if (!i) kprintf("No disk volumes mounted\n");
        return;
    }
    if (!strcmp(cmd,"sync") && argc == 1) rc = vfs_sync();
    else if (!strcmp(cmd,"umount") && argc == 2 && argv[1][0] == '/')
        rc = vfs_umount(argv[1]);
    else if (!strcmp(cmd,"mount") &&
             (argc == 3 || (argc == 4 && !strcmp(argv[1],"-r"))) &&
             argv[argc-1][0] == '/')
        rc = vfs_mount_disk(argv[argc-2],argv[argc-1],argc == 4);
    else {
        kprintf("Usage: mount [-r] /dev/partition /dir | umount /dir | df | sync\n");
        return;
    }
    if (rc) kprintf("%s failed (VFS %d)\n",cmd,rc);
    else kprintf("[OK] %s\n",cmd);
}

static void run_user(UINT32 argc, char* argv[], int shell) {
    if ((shell && argc != 1) || (!shell && argc < 2)) {
        kprintf("Usage: usershell | run PROGRAM [args...]\n");
        return;
    }
    const char* args[KSH_MAX_ARGS];
    char path[KSH_LINE_MAX + 6];
    const char* program = shell ? "/bin/sh" : argv[1];
    if (*program != '/') {
        kformat(path,sizeof(path),"/bin/%s",program);
        program = path;
    }
    args[0] = program;
    for (UINT32 i = 2; i < argc; ++i) args[i-1] = argv[i];
    int pid, status;
    int rc = exec_spawn_argv(program,program,shell ? 1 : (int)argc-1,args,0,&pid);
    if (rc != EXEC_OK && shell) {
        kprintf("/bin/sh: %s. Trying embedded shell.\n",exec_strerror(rc));
        rc = exec_rescue_shell(&pid);
    }
    if (rc != EXEC_OK) {
        kprintf("Cannot start %s (%s)\n",program,exec_strerror(rc));
        return;
    }
    if (task_join_code(pid,&status)) kprintf("%s exited (status %d)\n",program,status);
    else kprintf("Cannot wait for %s\n",program);
    if (vfs_sync()) kprintf("sync failed\n");
}

static void jShell_dispatch(UINT32 argc, char* argv[]) {
    const char* cmd = argv[0];

    if (strcmp(cmd, "help") == 0) {
        cmd_help();
    } else if (!strcmp(cmd,"usershell") || !strcmp(cmd,"run")) {
        run_user(argc,argv,!strcmp(cmd,"usershell"));
    } else if (strcmp(cmd, "cpuinfo") == 0) {
        char buf[256];
        cpu_snapshot(buf, sizeof(buf));
        kprintf("%s", buf);
    } else if (!strcmp(cmd,"sync") || !strcmp(cmd,"df") ||
               !strcmp(cmd,"mount") || !strcmp(cmd,"umount")) {
        recovery_storage(argc,argv);
    } else if (strcmp(cmd, "devices") == 0) {
        devices_dump();
    } else if (strcmp(cmd, "dmesg") == 0) {
        static const char* const levels[] = { "debug", "info", "warn", "error", "fatal" };
        UINT32 level = 0;
        if (argc > 1)
            while (level < LOG_LEVELS && strcmp(argv[1], levels[level])) level++;
        if (level == LOG_LEVELS || argc > 2)
            kprintf("Usage: dmesg [debug|info|warn|error|fatal]\n");
        else klog_dump((LogLevel)level, KLOG_RECORDS);
    } else if (strcmp(cmd, "uname") == 0 || strcmp(cmd, "version") == 0) {
        kprintf("jOS (%s) - preemptive kernel shell\n", ARCH_NAME);
    } else if (strcmp(cmd, "echo") == 0) {
        for (UINT32 i = 1U; i < argc; i++) {
            if (i > 1U) console_putc(' ');
            console_puts(argv[i]);
        }
        console_putc('\n');
    } else if (strcmp(cmd, "uptime") == 0 || strcmp(cmd, "ticks") == 0) {
        kprintf("uptime=%llu ms | ticks=%llu | freq=%llu Hz\n",
                (unsigned long long)time_get_ms(),
                (unsigned long long)time_get_ticks(),
                (unsigned long long)time_get_freq_hz());
    } else if (strcmp(cmd, "mem") == 0) {
        pmm_dump_stats();
    } else if (strcmp(cmd, "heap") == 0) {
        kheap_dump_stats();
        kprintf("[KHEAP] validate=%s\n", kheap_validate() ? "OK" : "FAIL");
    } else if (strcmp(cmd, "vmm") == 0) {
        vmm_dump_info();
    } else if (strcmp(cmd, "ps") == 0) {
        sched_dump_tasks();
    } else if (strcmp(cmd, "reap") == 0) {
        task_reap_dead();
        kprintf("[OK] Dead tasks reaped\n");
    } else if (strcmp(cmd, "sleep") == 0) {
        UINT64 ms = 0ULL;
        if (argc < 2U || !parse_u64(argv[1], &ms)) {
            kprintf("Usage: sleep <ms>\n");
            return;
        }
        UINT64 t0 = time_get_ms();
        task_sleep_ms(ms);
        kprintf("slept %llu ms\n", (unsigned long long)(time_get_ms() - t0));
    } else if (strcmp(cmd, "input") == 0) {
        kprintf("input_buf=%u B | dropped=%llu\n",
                INPUT_BUF_SIZE,
                (unsigned long long)input_get_dropped());
#if JOS_DEBUG
    } else if (strcmp(cmd, "spawn") == 0) {
        UINT64 count = 2ULL;
        if (argc >= 2U) {
            if (!parse_u64(argv[1], &count) || count == 0ULL || count > 8ULL) {
                kprintf("Usage: spawn [1..8]\n");
                return;
            }
        }
        for (UINT64 i = 1ULL; i <= count; i++) {
            int tid = task_create_detached("worker", demo_worker, (void*)(unsigned long)i, 0ULL);
            if (tid < 0) {
                kprintf("[ERR] task_create failed at worker %llu\n",
                        (unsigned long long)i);
                break;
            }
            kprintf("spawned worker %llu (tid=%d)\n", (unsigned long long)i, tid);
        }
    } else if (strcmp(cmd, "panic") == 0) {
        PANIC("%s", (argc >= 2U) ? argv[1] : "manual panic from jShell");
#endif
    } else {
        kprintf("Unknown command: '%s' (type 'help')\n", cmd);
    }
}

static void jShell_prompt(void) {
    console_set_color(FB_COLOR_CYAN, FB_COLOR_BLACK);
    kprintf("jShell> ");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}

void jShell_run(void) {
    char   line[KSH_LINE_MAX];
    char*  argv[KSH_MAX_ARGS];
    UINT32 len          = 0U;
    int    prev_was_cr  = 0;
    int    escape       = 0;

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    kprintf("\n[OK] jShell ready (type 'help')\n");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    jShell_prompt();

    while (1) {
        char c = input_getc();

        // Ignore unsupported terminal keys instead of inserting "[A" etc.
        if (c == 27) {
            escape = 1;
            continue;
        }
        if (escape == 1 && (c == '[' || c == 'O')) {
            escape = 2;
            continue;
        }
        if (escape == 2 && c >= ' ') {
            if (c >= '@' && c <= '~') escape = 0;
            continue;
        }
        escape = 0;
        if (c == 3) {
            len = 0;
            console_puts("^C\n");
            jShell_prompt();
            continue;
        }

        // Collapse CRLF pairs into a single newline submission.
        if (c == '\n' && prev_was_cr) {
            prev_was_cr = 0;
            continue;
        }
        prev_was_cr = (c == '\r');

        if (c == '\r' || c == '\n') {
            console_putc('\n');
            line[len] = '\0';

            UINT32 argc = tokenize(line, argv, KSH_MAX_ARGS);
            if (argc > 0U) {
                jShell_dispatch(argc, argv);
            }
            len = 0U;
            jShell_prompt();
            continue;
        }

        // Backspace (ASCII BS or DEL from serial terminals).
        if (c == '\b' || c == 0x7F) {
            if (len > 0U) {
                len--;
                console_puts("\b \b");
            }
            continue;
        }

        // Printable ASCII only.
        if ((UINT8)c >= 0x20U && (UINT8)c <= 0x7EU) {
            if (len < (KSH_LINE_MAX - 1U)) {
                line[len++] = c;
                console_putc(c);
            }
        }
    }
}
