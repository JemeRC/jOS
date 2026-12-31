// File: ./src/kernel/sched/task.c
// ==============================================================================
// jOS Portable Kernel Task, WaitQueue & Scheduler Implementation
// Target:      Architecture-agnostic (Kernel, UP with IRQ-masked critical paths)
// Description: Implements round-robin scheduling over a fixed pool of TCBs,
//              cooperative yield, timer-backed sleep, TASK_BLOCKED wait queues,
//              event-driven task_join(), deferred IRQ preemption, per-task VFS
//              file descriptors, and safe stack reclamation after task exit.
// ==============================================================================

#include <arch/capabilities.h>
#include <sched/task.h>
#include <arch/cpu.h>
#include <arch/time.h>
#include <mm/vmm.h>
#include <mm/kheap.h>
#include <fs/vfs.h>
#include <fs/devfs.h>
#include <lib/string.h>
#include <lib/kprintf.h>
#include <lib/panic.h>
#include <mm/vmm_arch.h>

static Task            g_tasks[SCHED_MAX_TASKS];
static Task*           g_current         = 0;
static Task*           g_idle_task       = 0;
static UINT32          g_quantum_ticks   = SCHED_DEFAULT_QUANTUM;
static volatile int    g_sched_ready     = 0;
static volatile int    g_preempt_enabled = 0;
static volatile int    g_need_resched    = 0;
static volatile UINT64 g_total_switches  = 0ULL;

// Dedicated idle thread: runs only when no other task is READY.
static void idle_entry(void* arg) {
    (void)arg;
    while (1) {
        arch_wait_for_interrupt();
        task_yield();
    }
}

// First C code executed by every newly created task.
// arch_context_switch() always runs with interrupts disabled, so re-enable
// them before jumping into the task body.
static void task_trampoline_entry(void) {
    Task* self = g_current;
    arch_enable_interrupts();

    if (self && self->entry) {
        self->entry(self->arg);
    }
    task_exit();
}

static void task_reap_dead_locked(void) {
    for (UINT32 i = 1U; i < SCHED_MAX_TASKS; i++) {
        Task* t = &g_tasks[i];
        if (t->used && t->detached && t->state == TASK_DEAD &&
            t->joiner_count == 0U && t->join_waiters.head == 0 && t != g_current) {
            if (t->stack_base) {
                kfree(t->stack_base);
            }
            if (t->as_root_phys != 0ULL) {
                vmm_arch_user_destroy(t->as_root_phys);
            }
            // Preserve the slot in the low bits but invalidate old handles.
            UINT32 next = t->id + SCHED_MAX_TASKS;
            memset(t, 0, sizeof(Task));
            t->id    = next <= 0x7FFFFFFFU ? next : i;
            t->state = TASK_UNUSED;
        }
    }
}

static int task_has_other_ready_locked(void) {
    for (UINT32 i = 0U; i < SCHED_MAX_TASKS; i++) {
        Task* t = &g_tasks[i];
        if (t->used && t != g_idle_task && t->state == TASK_READY) {
            return 1;
        }
    }
    return 0;
}

static Task* pick_next_locked(void) {
    UINT32 start = g_current ? ((g_current->id + 1U) % SCHED_MAX_TASKS) : 0U;

    for (UINT32 step = 0U; step < SCHED_MAX_TASKS; step++) {
        UINT32 idx = (start + step) % SCHED_MAX_TASKS;
        Task* t = &g_tasks[idx];
        if (t->used && t != g_idle_task && t->state == TASK_READY) {
            return t;
        }
    }
    return g_idle_task;
}

static void task_fpu_init_state(ArchFpuState* st) {
    memset(st, 0, sizeof(*st));
#if defined(__x86_64__)
    // x87 FCW = 0x037F (exceptions masked, 64-bit precision)
    // SSE MXCSR = 0x1F80 (all SIMD FP exceptions masked, round-to-nearest)
    UINT16 fcw   = 0x037FU;
    UINT32 mxcsr = 0x1F80U;
    memcpy(st->bytes + 0,  &fcw,   sizeof(fcw));
    memcpy(st->bytes + 24, &mxcsr, sizeof(mxcsr));
#endif
}

// Caller MUST hold interrupts disabled (arch_irq_save() or IRQ entry path).
static void sched_schedule_locked(void) {
    Task* prev = g_current;
    if (!prev) return;

    if (prev->state == TASK_RUNNING) {
        prev->state = TASK_READY;
    }

    Task* next = pick_next_locked();
    if (!next) {
        next = g_idle_task;
    }

    next->state        = TASK_RUNNING;
    next->quantum_left = g_quantum_ticks;
    g_need_resched     = 0;

    if (next == prev) {
        return;
    }

    g_current = next;
    next->switches++;
    g_total_switches++;

    if (cpu_caps.fp == CPU_FP_DOUBLE) {
        arch_fpu_save(&prev->fpu);
        arch_fpu_restore(&next->fpu);
    }
#if defined(__riscv)
    else if (cpu_caps.fp == CPU_FP_SINGLE) {
        arch_fpu_save_f(&prev->fpu);
        arch_fpu_restore_f(&next->fpu);
    }
#endif

    vmm_arch_activate_user(next->as_root_phys);
    arch_set_kernel_stack(next->kstack_top);

    arch_context_switch(&prev->sp, next->sp);
}

static int task_alloc_slot_locked(const char* name, TaskEntry entry, void* arg,
                                  UINT64 stack_size, UINT32 forced_slot) {
    if (!entry) return -1;

    if (stack_size == 0ULL) {
        stack_size = SCHED_DEFAULT_STACK_SIZE;
    }
    if (stack_size < 4096ULL) {
        stack_size = 4096ULL;
    }
    if (stack_size > ~0ULL - 15ULL) return -1;
    stack_size = (stack_size + 15ULL) & ~15ULL;

    UINT32 slot = SCHED_MAX_TASKS;
    if (forced_slot < SCHED_MAX_TASKS) {
        if (!g_tasks[forced_slot].used) {
            slot = forced_slot;
        }
    } else {
        for (UINT32 i = 2U; i < SCHED_MAX_TASKS; i++) {
            if (!g_tasks[i].used) {
                slot = i;
                break;
            }
        }
    }
    if (slot >= SCHED_MAX_TASKS) {
        return -1;
    }

    UINT8* stack = (UINT8*)kmalloc(stack_size);
    if (!stack) {
        return -1;
    }
    memset(stack, 0, (size_t)stack_size);

    UINT64 stack_top = ((UINT64)(unsigned long)stack + stack_size) & ~15ULL;

    Task* t = &g_tasks[slot];
    UINT32 id = t->id;
    memset(t, 0, sizeof(Task));
    task_fpu_init_state(&t->fpu);
    t->id           = id;
    t->parent_id    = g_current->id;
    memcpy(t->cwd, g_current->cwd, sizeof(t->cwd));
    memcpy(t->env, g_current->env, sizeof(t->env));
    t->used         = 1;
    t->state        = TASK_READY;
    if (!name) name = "task";
    memcpy(t->name, name, strnlen(name, sizeof(t->name) - 1U));
    t->stack_base   = stack;
    t->stack_size   = stack_size;
    t->kstack_top   = stack_top;
    t->entry        = entry;
    t->arg          = arg;
    t->quantum_left = g_quantum_ticks;
    t->exit_code    = 0;
    wq_init(&t->join_waiters);
    wq_init(&t->child_exit);
    t->sp           = arch_task_stack_init(stack_top, task_trampoline_entry);
    return (int)slot;
}


// ==============================================================================
// 1. WAITQUEUE PRIMITIVES
// ==============================================================================

void wq_init(WaitQueue* wq) {
    if (!wq) return;
    wq->head = 0;
    wq->tail = 0;
}

int wq_is_empty(const WaitQueue* wq) {
    if (!wq) return 1;
    UINT64 flags = arch_irq_save();
    int empty    = (wq->head == 0);
    arch_irq_restore(flags);
    return empty;
}

void wq_wait_locked(WaitQueue* wq) {
    if (!wq) return;
    if (!g_sched_ready || !g_current) {
        PANIC("SCHED: wq_wait_locked called before sched_init");
    }
    if (g_current == g_idle_task) {
        PANIC("SCHED: idle task cannot block on a WaitQueue");
    }
    if (g_current->state == TASK_DEAD) {
        PANIC("SCHED: dead task cannot block on a WaitQueue");
    }
    if (g_current->waiting_on != 0) {
        PANIC("SCHED: task '%s' is already queued on a WaitQueue",
              g_current->name);
    }

    g_current->wait_next  = 0;
    g_current->waiting_on = wq;
    if (wq->tail) {
        wq->tail->wait_next = g_current;
    } else {
        wq->head = g_current;
    }
    wq->tail = g_current;

    g_current->state = TASK_BLOCKED;
    sched_schedule_locked();
}

Task* wq_wake_one_locked(WaitQueue* wq) {
    if (!wq || !wq->head) return 0;

    Task* t  = wq->head;
    wq->head = t->wait_next;
    if (!wq->head) {
        wq->tail = 0;
    }

    if (t->waiting_on != wq) {
        PANIC("SCHED: WaitQueue link mismatch while waking task '%s'",
              t->name);
    }
    t->wait_next  = 0;
    t->waiting_on = 0;

    if (t->state == TASK_BLOCKED) {
        t->state = TASK_READY;
        if (g_current == g_idle_task && t != g_idle_task) {
            g_need_resched = 1;
        }
    }
    return t;
}

UINT32 wq_wake_all_locked(WaitQueue* wq) {
    UINT32 woken = 0U;
    while (wq_wake_one_locked(wq) != 0) {
        woken++;
    }
    return woken;
}

Task* wq_wake_one(WaitQueue* wq) {
    if (!wq) return 0;
    UINT64 flags = arch_irq_save();
    Task* t      = wq_wake_one_locked(wq);
    arch_irq_restore(flags);
    return t;
}

UINT32 wq_wake_all(WaitQueue* wq) {
    if (!wq) return 0U;
    UINT64 flags = arch_irq_save();
    UINT32 woken = wq_wake_all_locked(wq);
    arch_irq_restore(flags);
    return woken;
}


// ==============================================================================
// 2. PER-TASK VFS FILE DESCRIPTOR TABLE
// ==============================================================================

int task_fd_init_stdio(Task* t) {
    if (!t) return VFS_ERR_INVAL;

    UINT64 flags = arch_irq_save();
    if (t->fds[0] != 0 || t->fds[1] != 0 || t->fds[2] != 0) {
        arch_irq_restore(flags);
        return VFS_ERR_BUSY;
    }
    arch_irq_restore(flags);

    // A user launch inherits only standard streams. In particular it must
    // not inherit the shell's temporary pipe ends or saved descriptors.
    if (g_current->as_root_phys && t != g_current) {
        for (int i = 0; i < 3; i++) {
            VfsFile* f = g_current->fds[i];
            if (!f || (g_current->fd_flags[i] & SYS_FD_CLOEXEC)) continue;
            if (i == 0 && t->background && devfs_is_console(f->node)) {
                int rc = vfs_open("/dev/null", VFS_O_RDONLY, &t->fds[0]);
                if (rc != VFS_OK) return rc;
            } else {
                vfs_file_ref(f);
                t->fds[i] = f;
            }
        }
        return VFS_OK;
    }

    VfsFile* f_in  = 0;
    VfsFile* f_out = 0;
    VfsFile* f_err = 0;

    int rc = vfs_open(t->background ? "/dev/null" : "/dev/console", VFS_O_RDONLY, &f_in);
    if (rc != VFS_OK) return rc;

    rc = vfs_open("/dev/console", VFS_O_WRONLY, &f_out);
    if (rc != VFS_OK) {
        vfs_close(f_in);
        return rc;
    }

    rc = vfs_open("/dev/console", VFS_O_WRONLY, &f_err);
    if (rc != VFS_OK) {
        vfs_close(f_in);
        vfs_close(f_out);
        return rc;
    }

    flags = arch_irq_save();
    if (t->fds[0] != 0 || t->fds[1] != 0 || t->fds[2] != 0) {
        arch_irq_restore(flags);
        vfs_close(f_in);
        vfs_close(f_out);
        vfs_close(f_err);
        return VFS_ERR_BUSY;
    }
    t->fds[0] = f_in;
    t->fds[1] = f_out;
    t->fds[2] = f_err;
    arch_irq_restore(flags);
    return VFS_OK;
}

// Only the running task can open descriptors in its private table. It
// cannot issue a second open while blocked in the VFS.
int task_fd_open(Task* t, const char* path, UINT32 flags) {
    if (!t || t != g_current) return VFS_ERR_INVAL;
    for (UINT32 i = 0U; i < TASK_MAX_FDS; i++) {
        if (t->fds[i]) continue;
        VfsFile* file = 0;
        int rc = vfs_open(path, flags, &file);
        if (rc != VFS_OK) return rc;
        t->fds[i] = file;
        return (int)i;
    }
    return VFS_ERR_MFILE;
}

struct VfsFile* task_fd_get(Task* t, int fd) {
    if (!t || fd < 0 || (UINT32)fd >= TASK_MAX_FDS) return 0;

    UINT64 flags = arch_irq_save();
    struct VfsFile* f = t->fds[fd];
    arch_irq_restore(flags);
    return f;
}

int task_fd_dup(Task* t, int src, int dst, int exact) {
    if (!t || t != g_current) return SYS_ERR_INVAL;
    VfsFile* file = task_fd_get(t, src);
    if (!file) return SYS_ERR_BADF;
    if (dst < 0 || (UINT32)dst >= TASK_MAX_FDS)
        return exact ? SYS_ERR_BADF : SYS_ERR_INVAL;
    if (exact && src == dst) return dst;

    // As in task_fd_open, only this task can change its descriptor table.
    if (!exact) {
        while ((UINT32)dst < TASK_MAX_FDS && t->fds[dst]) dst++;
        if ((UINT32)dst == TASK_MAX_FDS) return SYS_ERR_MFILE;
    }
    VfsFile* replaced = t->fds[dst];
    vfs_file_ref(file);
    t->fds[dst] = file;
    t->fd_flags[dst] = 0;
    if (replaced) vfs_close(replaced);
    return dst;
}

int task_fd_close(Task* t, int fd) {
    if (!t || fd < 0 || (UINT32)fd >= TASK_MAX_FDS) return VFS_ERR_INVAL;

    UINT64 flags = arch_irq_save();
    struct VfsFile* f = t->fds[fd];
    if (!f) {
        arch_irq_restore(flags);
        return VFS_ERR_NOENT;
    }
    t->fds[fd] = 0;
    t->fd_flags[fd] = 0;
    arch_irq_restore(flags);

    return vfs_close(f);
}

void task_fd_close_all(Task* t) {
    if (!t) return;

    struct VfsFile* to_close[TASK_MAX_FDS];
    UINT32 count = 0U;

    UINT64 flags = arch_irq_save();
    for (UINT32 i = 0U; i < TASK_MAX_FDS; i++) {
        if (t->fds[i] != 0) {
            to_close[count++] = t->fds[i];
            t->fds[i]         = 0;
            t->fd_flags[i]    = 0;
        }
    }
    arch_irq_restore(flags);

    for (UINT32 i = 0U; i < count; i++) {
        vfs_close(to_close[i]);
    }
}


// ==============================================================================
// 3. SCHEDULER PUBLIC API
// ==============================================================================

void sched_init(void) {
    UINT64 flags = arch_irq_save();

    memset(g_tasks, 0, sizeof(g_tasks));
    for (UINT32 i = 0U; i < SCHED_MAX_TASKS; i++) {
        g_tasks[i].id = i;
        wq_init(&g_tasks[i].join_waiters);
    }

    // Slot 0 represents the currently running kernel_main() context.
    Task* boot         = &g_tasks[0];
    memcpy(boot->cwd, "/", 2);
    boot->used         = 1;
    boot->state        = TASK_RUNNING;
    memcpy(boot->name, "boot", sizeof("boot"));
    boot->stack_base   = 0;
    boot->stack_size   = 0;
    boot->kstack_top   = vmm_get_kernel_stack_top();
    boot->quantum_left = g_quantum_ticks;
    boot->switches     = 1ULL;
    task_fpu_init_state(&boot->fpu);
    g_current          = boot;

    // Slot 1 stays reserved for init even if debug tasks run before it.
    int idle_tid = task_alloc_slot_locked("idle", idle_entry, 0, 8192ULL, SCHED_MAX_TASKS-1U);
    if (idle_tid != (int)SCHED_MAX_TASKS-1) {
        PANIC("SCHED: failed to create idle task");
    }
    g_idle_task = &g_tasks[idle_tid];

    g_preempt_enabled = 0;
    g_need_resched    = 0;
    g_total_switches  = 0ULL;
    g_sched_ready     = 1;

    arch_irq_restore(flags);
    boot_trace("[OK] Scheduler initialized (max_tasks=%u, default_stack=%llu KiB, quantum=%u ticks)\n",
            SCHED_MAX_TASKS,
            (unsigned long long)(SCHED_DEFAULT_STACK_SIZE / 1024ULL),
            g_quantum_ticks);
}

int sched_is_ready(void) {
    return g_sched_ready;
}

static int create_thread(const char* name, TaskEntry entry, void* arg,
                         UINT64 stack_size, int detached) {
    if (!g_sched_ready) return -1;
    UINT64 flags = arch_irq_save();
    task_reap_dead_locked();
    int tid = task_alloc_slot_locked(name, entry, arg, stack_size, SCHED_MAX_TASKS);
    if (tid >= 0) {
        g_tasks[tid].detached = detached;
        tid = (int)g_tasks[tid].id;
    }
    arch_irq_restore(flags);
    return tid;
}

int task_create(const char* name, TaskEntry entry, void* arg, UINT64 stack_size) {
    return create_thread(name, entry, arg, stack_size, 0);
}

int task_create_detached(const char* name, TaskEntry entry, void* arg, UINT64 stack_size) {
    return create_thread(name, entry, arg, stack_size, 1);
}

static void user_task_trampoline(void* arg) {
    (void)arg;
    Task* self = g_current;
    if (!self || self->as_root_phys == 0ULL) {
        task_exit_code(-1);
    }
    task_check_interrupt();
    arch_enter_user_mode(self->user_entry, self->user_sp, self->kstack_top);
    task_exit_code(-1);
}

int task_create_user(const char* name, UINT64 as_root_phys,
                     UINT64 user_entry, UINT64 user_sp, UINT64 kstack_size, UINT32 spawn_flags,
                     ProcessABI abi) {
    if (!g_sched_ready || as_root_phys == 0ULL || user_entry == 0ULL || user_sp == 0ULL) {
        return -1;
    }

    UINT64 flags = arch_irq_save();
    task_reap_dead_locked();
    unsigned slot = SCHED_MAX_TASKS;
    if (spawn_flags & TASK_SPAWN_INIT) {
        if (spawn_flags != TASK_SPAWN_INIT || g_current != &g_tasks[0] ||
            g_tasks[1].id != 1 || abi != ABI_JOS) {
            arch_irq_restore(flags);
            return -1;
        }
        slot = 1;
    }
    int tid = task_alloc_slot_locked(name, user_task_trampoline, 0, kstack_size, slot);
    if (tid < 0) {
        arch_irq_restore(flags);
        return -1;
    }

    Task* t = &g_tasks[tid];
    tid = (int)t->id;
    // Hold in TASK_BLOCKED while opening stdio so the scheduler cannot run it
    // before FDs 0..2 are wired.
    t->state        = TASK_BLOCKED;
    t->background   = (spawn_flags & SYS_SPAWN_BACKGROUND) || g_current->background;
    t->abi          = abi;
    t->pipeline     = (spawn_flags & SYS_SPAWN_PIPELINE) != 0;
    t->as_root_phys = as_root_phys;
    t->user_brk     = SYS_HEAP_BASE;
    t->user_entry   = user_entry;
    t->user_sp      = user_sp;
    arch_irq_restore(flags);

    if (task_fd_init_stdio(t) != VFS_OK) {
        flags = arch_irq_save();
        if (t->stack_base) {
            kfree(t->stack_base);
        }
        memset(t, 0, sizeof(Task));
        t->id    = (UINT32)tid;
        t->state = TASK_UNUSED;
        arch_irq_restore(flags);
        return -1;
    }

    flags = arch_irq_save();
    t->state = TASK_READY;
    arch_irq_restore(flags);
    return tid;
}

void task_yield(void) {
    if (!g_sched_ready) return;
    UINT64 flags = arch_irq_save();
    sched_schedule_locked();
    arch_irq_restore(flags);
}

void task_sleep_ms(UINT64 ms) {
    if (!g_sched_ready) return;
    if (ms == 0ULL) {
        task_yield();
        return;
    }

    UINT64 flags  = arch_irq_save();
    if (g_current->interrupted) {
        arch_irq_restore(flags);
        return;
    }
    UINT64 now_ms = time_get_ms();
    UINT64 wake   = now_ms + ms;
    if (wake < now_ms) {
        wake = ~0ULL;
    }

    g_current->wake_ms = wake;
    g_current->state   = TASK_SLEEPING;
    sched_schedule_locked();
    arch_irq_restore(flags);
}

__attribute__((noreturn))
void task_exit_code(int code) {
    // Release open VFS descriptors while interrupts remain enabled so VFS
    // mutexes (e.g. tmpfs release) can be acquired cleanly.
    task_fd_close_all(g_current);

    arch_disable_interrupts();
    // A departed parent can no longer collect its children's statuses.
    for (UINT32 i = 2U; i < SCHED_MAX_TASKS; i++) {
        if (g_tasks[i].used && g_tasks[i].parent_id == g_current->id) {
            g_tasks[i].detached = 1;
            g_tasks[i].parent_id = 0;
        }
    }
    g_current->exit_code = code;
    g_current->state     = TASK_DEAD;
    g_need_resched       = 0;
    wq_wake_all_locked(&g_current->join_waiters);
    Task* parent = &g_tasks[g_current->parent_id % SCHED_MAX_TASKS];
    if (!g_current->detached && parent->used && parent->id == g_current->parent_id)
        wq_wake_all_locked(&parent->child_exit);
    sched_schedule_locked();
    arch_halt_forever();
}

__attribute__((noreturn))
void task_exit(void) {
    task_exit_code(0);
}

// Caller holds the VFS namespace lock. Compare whole path components so
// that /mnt/a and /mnt/abc remain independent. FAT short names fold ASCII.
static int cwd_matches(const char* cwd, const char* path, UINT64 mount_len) {
    for (UINT64 i = 0; *path; ++i, ++path, ++cwd) {
        int fold_case = mount_len && (mount_len == 1 || i > mount_len);
        char a = *cwd, b = *path;
        if (fold_case && a >= 'a' && a <= 'z') a -= 'a'-'A';
        if (fold_case && b >= 'a' && b <= 'z') b -= 'a'-'A';
        if (a != b) return 0;
    }
    return !*cwd || *cwd == '/';
}

int task_cwd_under(const char* path, UINT64 mount_len) {
    UINT64 flags = arch_irq_save();
    int busy = 0;
    for (UINT32 i = 0; i < SCHED_MAX_TASKS; i++) {
        const Task* t = &g_tasks[i];
        if (t->used && t->state != TASK_DEAD && cwd_matches(t->cwd,path,mount_len)) {
            busy = 1;
            break;
        }
    }
    arch_irq_restore(flags);
    return busy;
}

// Called while VFS serializes directory changes and unlink.
int task_cwd_in_use(const char* path) {
    UINT64 flags = arch_irq_save();
    int busy = 0;
    for (UINT32 i = 0; i < SCHED_MAX_TASKS; i++) {
        const Task* t = &g_tasks[i];
        if (t->used && t->state != TASK_DEAD && !strcmp(t->cwd, path)) {
            busy = 1;
            break;
        }
    }
    arch_irq_restore(flags);
    return busy;
}

static Task* user_child_locked(int tid) {
    if (tid < 2 || !g_current) return 0;
    Task* t = &g_tasks[(UINT32)tid % SCHED_MAX_TASKS];
    if (!t->used || !t->as_root_phys || t->id != (UINT32)tid ||
        t->parent_id != g_current->id || t->detached) return 0;
    return t;
}

// Single-threaded processes own their joinable children until task_join_code.
int task_wait_any(int nohang) {
    UINT64 flags = arch_irq_save();
    for (;;) {
        int found = 0;
        for (UINT32 i = 2; i < SCHED_MAX_TASKS; ++i) {
            Task* child = user_child_locked((int)g_tasks[i].id);
            if (!child) continue;
            if (child->state == TASK_DEAD) {
                int tid = (int)child->id;
                arch_irq_restore(flags);
                return tid;
            }
            found = 1;
        }
        if (!found || nohang || g_current->interrupted) {
            arch_irq_restore(flags);
            return found ? 0 : -1;
        }
        // Check and enqueue with interrupts masked to avoid missing an exit.
        wq_wait_locked(&g_current->child_exit);
    }
}

int task_child_status(int tid) {
    UINT64 flags = arch_irq_save();
    Task* t = user_child_locked(tid);
    int status = t ? (t->state == TASK_DEAD) : -1;
    arch_irq_restore(flags);
    return status;
}

// IRQ handlers only request cancellation. Never discard an active kernel
// stack or release a process while it holds a filesystem lock.
static void interrupt_locked(Task* t) {
    t->interrupted = 1;
    if (t->waiting_on && (t->pipe_wait || t->waiting_on == &t->child_exit))
        wq_wake_all_locked(t->waiting_on);
    if (t->state == TASK_SLEEPING) {
        t->state = TASK_READY;
        t->wake_ms = 0;
        g_need_resched = 1;
    }
}

int task_interrupt_child(int tid) {
    UINT64 flags = arch_irq_save();
    Task* t = user_child_locked(tid);
    int ok = t && t->state != TASK_DEAD;
    if (ok) {
        for (; t && t->as_root_phys; t = t->waiting_child) interrupt_locked(t);
    }
    arch_irq_restore(flags);
    return ok;
}

int task_interrupt_foreground(void) {
    UINT64 flags = arch_irq_save();
    // Boot waits for init, which waits for the shell. Ctrl+C at a prompt belongs
    // to the line editor. Otherwise interrupt the innermost waited command.
    Task* init = g_tasks[0].waiting_child;
    Task* t = init == &g_tasks[1] ? init->waiting_child : init;
    // jShell can also wait directly on a command or a new login shell.
    if (t && (init == &g_tasks[1] || !strcmp(t->name,"/bin/sh")))
        t = t->waiting_child;
    while (t && t->waiting_child && !t->pipeline) t = t->waiting_child;
    if (t && t->pipeline && !t->background) {
        for (UINT32 i = 2; i < SCHED_MAX_TASKS; i++) {
            Task* p = &g_tasks[i];
            if (!p->used || !p->pipeline || p->background || p->state == TASK_DEAD ||
                p->parent_id != t->parent_id) continue;
            for (; p && p->as_root_phys; p = p->waiting_child) interrupt_locked(p);
        }
        arch_irq_restore(flags);
        return 1;
    }
    int ok = t && t->as_root_phys && t->state != TASK_DEAD;
    if (ok) interrupt_locked(t);
    arch_irq_restore(flags);
    return ok;
}

void task_check_interrupt(void) {
    if (g_current && g_current->as_root_phys && g_current->interrupted)
        task_exit_code(130);
}

int task_join_code(int tid, int* out_code) {
    if (!g_sched_ready || tid < 1 || (tid == 1 && g_current != &g_tasks[0])) return 0;
    UINT64 flags = arch_irq_save();
    Task* t = &g_tasks[(UINT32)tid % SCHED_MAX_TASKS];
    if (!t->used || t == g_idle_task || t->id != (UINT32)tid || t == g_current || t->detached ||
        (g_current->as_root_phys && t->parent_id != g_current->id)) {
        arch_irq_restore(flags);
        return 0;
    }

    g_current->waiting_child = t;
    t->joiner_count++;
    while (t->used && t->state != TASK_DEAD) {
        wq_wait_locked(&t->join_waiters);
    }

    g_current->waiting_child = 0;
    if (t->used && t->joiner_count > 0U) {
        if (out_code) {
            *out_code = t->exit_code;
        }
        t->joiner_count--;
        if (t->state == TASK_DEAD && t->joiner_count == 0U) {
            t->detached = 1;
            task_reap_dead_locked();
        }
    }
    arch_irq_restore(flags);
    return 1;
}

int task_join(int tid) {
    return task_join_code(tid, 0);
}

void task_reap_dead(void) {
    if (!g_sched_ready) return;
    UINT64 flags = arch_irq_save();
    task_reap_dead_locked();
    arch_irq_restore(flags);
}

void sched_set_preempt(int enabled) {
    UINT64 flags = arch_irq_save();
    g_preempt_enabled = enabled ? 1 : 0;
    if (!g_preempt_enabled) {
        g_need_resched = 0;
    }
    arch_irq_restore(flags);
}

void sched_set_quantum(UINT32 ticks) {
    if (ticks == 0U) ticks = 1U;
    UINT64 flags = arch_irq_save();
    g_quantum_ticks = ticks;
    if (g_current && g_current->quantum_left > ticks) {
        g_current->quantum_left = ticks;
    }
    arch_irq_restore(flags);
}

void sched_on_tick(void) {
    if (!g_sched_ready) return;

    UINT64 now_ms = time_get_ms();
    int woke_any  = 0;

    for (UINT32 i = 0U; i < SCHED_MAX_TASKS; i++) {
        Task* t = &g_tasks[i];
        if (t->used && t->state == TASK_SLEEPING && now_ms >= t->wake_ms) {
            t->state   = TASK_READY;
            t->wake_ms = 0ULL;
            woke_any   = 1;
        }
    }

    if (woke_any && g_current == g_idle_task) {
        g_need_resched = 1;
    }

    if (!g_preempt_enabled) {
        return;
    }

    if (g_current == g_idle_task) {
        if (task_has_other_ready_locked()) {
            g_need_resched = 1;
        }
        return;
    }

    if (g_current && g_current->quantum_left > 0U) {
        g_current->quantum_left--;
    }
    if (g_current && g_current->quantum_left == 0U) {
        g_need_resched = 1;
    }
}

void sched_preempt_if_needed(void) {
    if (!g_sched_ready || !g_need_resched) return;
    UINT64 flags = arch_irq_save();
    if (g_need_resched) {
        g_need_resched = 0;
        sched_schedule_locked();
    }
    arch_irq_restore(flags);
}

Task* task_current(void) {
    return g_current;
}

UINT64 task_get_kstack_top(const Task* t) {
    return t ? t->kstack_top : 0ULL;
}

UINT64 sched_get_total_switches(void) {
    UINT64 flags = arch_irq_save();
    UINT64 s = g_total_switches;
    arch_irq_restore(flags);
    return s;
}

static const char* task_state_str(TaskState state) {
    switch (state) {
        case TASK_UNUSED:   return "UNUSED";
        case TASK_READY:    return "READY";
        case TASK_RUNNING:  return "RUNNING";
        case TASK_SLEEPING: return "SLEEP";
        case TASK_BLOCKED:  return "BLOCKED";
        case TASK_DEAD:     return "DEAD";
        default:            return "?";
    }
}

typedef struct {
    UINT32      id;
    UINT32      parent;
    TaskState   state;
    UINT64      switches;
    char        name[TASK_NAME_MAX];
} TaskSnap;

typedef struct {
    TaskSnap tasks[SCHED_MAX_TASKS];
    UINT32 count, quantum;
    UINT64 total_sw;
    int preempt;
} SchedSnapshot;

static void collect_tasks(SchedSnapshot* view) {
    UINT64 flags = arch_irq_save();
    view->total_sw = g_total_switches;
    view->quantum = g_quantum_ticks;
    view->preempt = g_preempt_enabled;
    view->count = 0;
    for (UINT32 i = 0; i < SCHED_MAX_TASKS; ++i) {
        Task* t = &g_tasks[i];
        if (!t->used) continue;
        TaskSnap* snap = &view->tasks[view->count++];
        snap->id = t->id;
        snap->parent = t->parent_id;
        snap->state = t->state;
        snap->switches = t->switches;
        memcpy(snap->name, t->name, sizeof(t->name));
        snap->name[TASK_NAME_MAX - 1] = 0;
    }
    arch_irq_restore(flags);
}

size_t sched_snapshot(char* buf, size_t capacity) {
    SchedSnapshot view;
    collect_tasks(&view);
    size_t used = kformat(buf, capacity, "PID PPID STATE SWITCHES NAME\n");
    for (UINT32 i = 0; i < view.count; ++i) {
        const TaskSnap* t = &view.tasks[i];
        used += kformat(buf + used, capacity - used, "%u %u %s %llu %s\n",
                        t->id, t->parent, task_state_str(t->state),
                        (unsigned long long)t->switches, t->name);
    }
    return used;
}

void sched_dump_tasks(void) {
    SchedSnapshot view;
    collect_tasks(&view);
    const TaskSnap* snaps = view.tasks;
    UINT32 count = view.count;
    kprintf("Tasks (%u active | preempt=%d | quantum=%u ticks | switches=%llu):\n",
            count, view.preempt, view.quantum, (unsigned long long)view.total_sw);
    kprintf("  ID  STATE    SWITCHES  NAME\n");
    for (UINT32 i = 0U; i < count; i++) {
        kprintf("  %2u  %s  %llu  %s\n",
                snaps[i].id,
                task_state_str(snaps[i].state),
                (unsigned long long)snaps[i].switches,
                snaps[i].name);
    }
}
