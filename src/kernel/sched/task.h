// File: ./src/kernel/sched/task.h
// ==============================================================================
// jOS Portable Kernel Task, WaitQueue & Scheduler Header
// Target:      Architecture-agnostic (Kernel, single-core cooperative/preemptive)
// Description: Declares fixed-slot kernel threads (TCBs), round-robin scheduling,
//              TASK_BLOCKED wait queues, event-driven join/reap lifecycle,
//              non-busy sleep, deferred preemption hooks, and per-task VFS
//              file descriptor tables.
// ==============================================================================

#ifndef SCHED_TASK_H
#define SCHED_TASK_H

#include <syscall_abi.h>
#include <image.h>
#include <stddef.h>

// Only the boot task can create PID 1. This bit is rejected by SYS_SPAWN.
#define TASK_SPAWN_INIT (1U << 31)
#define SCHED_MAX_TASKS          32U
#define SCHED_DEFAULT_STACK_SIZE (16U * 1024U)
#define SCHED_DEFAULT_QUANTUM    2U   // 2 ticks = 20 ms at 100 Hz
#define TASK_NAME_MAX            64U
#define TASK_MAX_FDS             16U

#if defined(__x86_64__)
#define ARCH_FPU_STATE_SIZE 512U   // FXSAVE64 / FXRSTOR64 area
#elif defined(__aarch64__)
#define ARCH_FPU_STATE_SIZE 528U   // q0-q31 (512 B) + FPCR (8 B) + FPSR (8 B)
#elif defined(__riscv) && (__riscv_xlen == 64)
#define ARCH_FPU_STATE_SIZE 272U   // f0-f31 (256 B) + fcsr (8 B) + pad (8 B)
#else
#error "Unsupported architecture for FPU/SIMD context state"
#endif

typedef struct __attribute__((aligned(16))) {
    UINT8 bytes[ARCH_FPU_STATE_SIZE];
} ArchFpuState;

typedef char task_chk_fpu_align[(_Alignof(ArchFpuState) >= 16U) ? 1 : -1];
typedef char task_chk_fpu_size[((sizeof(ArchFpuState) == ARCH_FPU_STATE_SIZE) &&
                                ((ARCH_FPU_STATE_SIZE % 16U) == 0U)) ? 1 : -1];

typedef enum {
    TASK_UNUSED = 0,
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_BLOCKED,
    TASK_DEAD
} TaskState;

typedef void (*TaskEntry)(void* arg);

typedef struct Task Task;
struct VfsFile;

// Intrusive FIFO queue of TASK_BLOCKED threads (zero dynamic allocation).
typedef struct WaitQueue {
    Task* head;
    Task* tail;
} WaitQueue;

struct Task {
    UINT32          id;
    int             used;
    TaskState       state;
    char            name[TASK_NAME_MAX];
    UINT32          parent_id;
    char            cwd[SYS_PATH_MAX];
    SysEnvVar       env[SYS_ENV_MAX];
    int             background;         // No access to interactive input
    int             interrupted;        // Delivered only at a user return boundary
    ProcessABI      abi;                // Fixed before the first user instruction
    int             pipeline;           // Member of a multi-command pipeline
    int             pipe_wait;          // Interruptible pipe wait, with IRQs masked
    Task*           waiting_child;
    int             detached;           // Reclaim on exit without waiting for join

    UINT64          sp;                 // Saved SP for arch_context_switch()
    UINT8*          stack_base;         // Heap-allocated base (NULL for boot task)
    UINT64          stack_size;
    UINT64          kstack_top;         // Top of kernel stack (for Ring3/EL0/U-mode traps)
    ArchFpuState    fpu;                // Eagerly saved/restored FPU/SIMD state

    UINT64          as_root_phys;       // Isolated user page-table root (0 = kernel)
    UINT64          user_brk;           // First byte past the process heap
    UINT64          user_entry;         // Initial Ring 3 / EL0 / U-mode PC
    UINT64          user_sp;            // Initial Ring 3 / EL0 / U-mode SP

    TaskEntry       entry;
    void*           arg;

    UINT64          wake_ms;            // Target monotonic time for TASK_SLEEPING
    UINT32          quantum_left;       // Remaining ticks before preemptive yield
    UINT64          switches;           // Diagnostic count of times scheduled in
    int             exit_code;          // Status passed to task_exit_code()

    UINT8 fd_flags[TASK_MAX_FDS];        // Per descriptor, even after dup.
    struct VfsFile* fds[TASK_MAX_FDS];  // Per-task open VFS file descriptor table

    Task*           wait_next;          // Next blocked task in WaitQueue FIFO
    WaitQueue*      waiting_on;         // Queue this task is blocked on (NULL if unqueued)
    WaitQueue       child_exit;         // Parent waiting for any user child
    WaitQueue       join_waiters;       // Tasks blocked in task_join() for this task
    UINT32          joiner_count;       // Prevents reaping while joiners hold a reference
};

// ---- Scheduler lifecycle ----
void   sched_init(void);
int    sched_is_ready(void);

int    task_create(const char* name, TaskEntry entry, void* arg, UINT64 stack_size);
int    task_create_detached(const char* name, TaskEntry entry, void* arg, UINT64 stack_size);
int    task_create_user(const char* name, UINT64 as_root_phys,
                        UINT64 user_entry, UINT64 user_sp, UINT64 kstack_size, UINT32 spawn_flags,
                        ProcessABI abi);

extern void arch_enter_user_mode(UINT64 entry, UINT64 user_sp, UINT64 kstack_top);

void   task_yield(void);
void   task_sleep_ms(UINT64 ms);
__attribute__((noreturn)) void task_exit(void);
__attribute__((noreturn)) void task_exit_code(int code);

// Blocks (TASK_BLOCKED) until task 'tid' reaches TASK_DEAD, then reaps it once
// the last joiner finishes. Returns 1 on success, 0 if tid is invalid.
int    task_join(int tid);
int    task_join_code(int tid, int* out_code);
void   task_reap_dead(void);
int    task_cwd_in_use(const char* path);
int    task_cwd_under(const char* path, UINT64 mount_len);
int    task_wait_any(int nohang);   // -1 no child, 0 running, >0 ready to join
int    task_child_status(int tid);  // -1 invalid, 0 running, 1 exited
int    task_interrupt_child(int tid);
int    task_interrupt_foreground(void);
void   task_check_interrupt(void);

void   sched_set_preempt(int enabled);
void   sched_set_quantum(UINT32 ticks);
void   sched_on_tick(void);
void   sched_preempt_if_needed(void);

Task*  task_current(void);
UINT64 task_get_kstack_top(const Task* t);
UINT64 sched_get_total_switches(void);
void   sched_dump_tasks(void);
size_t sched_snapshot(char* buf, size_t capacity);

// ---- Per-task VFS file descriptor helpers ----
int             task_fd_init_stdio(Task* t);
// Returns the new descriptor, or a negative VFS error.
int             task_fd_dup(Task* t, int src, int dst, int exact);
int             task_fd_open(Task* t, const char* path, UINT32 flags);
struct VfsFile* task_fd_get(Task* t, int fd);
int             task_fd_close(Task* t, int fd);
void            task_fd_close_all(Task* t);

// ---- WaitQueue primitives (intrusive FIFO, zero allocation) ----
void   wq_init(WaitQueue* wq);
int    wq_is_empty(const WaitQueue* wq);

// Caller MUST hold interrupts disabled (arch_irq_save()) and re-check the wait
// condition in a loop around wq_wait_locked() to prevent lost wakeups.
void   wq_wait_locked(WaitQueue* wq);

// Wakes the head waiter (returns it, or NULL if empty). Caller holds IRQ mask.
Task*  wq_wake_one_locked(WaitQueue* wq);

// Wakes all queued waiters and returns the count woken. Caller holds IRQ mask.
UINT32 wq_wake_all_locked(WaitQueue* wq);

// IRQ-safe wrappers suitable for waking tasks directly from hardware IRQs.
Task*  wq_wake_one(WaitQueue* wq);
UINT32 wq_wake_all(WaitQueue* wq);

// ---- Architecture hooks (implemented in arch/*/switch.S) ----
void   arch_context_switch(UINT64* old_sp, UINT64 new_sp);
#if defined(__riscv)
void   arch_fpu_save_f(ArchFpuState* state);
void   arch_fpu_restore_f(const ArchFpuState* state);
#endif
void   arch_fpu_save(ArchFpuState* state);
void   arch_fpu_restore(const ArchFpuState* state);
UINT64 arch_task_stack_init(UINT64 stack_top, void (*trampoline)(void));

#endif
