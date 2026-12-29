// File: ./src/kernel/sync/sync.h
// ==============================================================================
// jOS Kernel Synchronization Primitives Header
// Target:      Architecture-agnostic (Kernel, single-core preemptive)
// Description: Declares sleeping non-recursive Mutex and counting Semaphore
//              built on top of WaitQueue and arch_irq_save()/arch_irq_restore().
//              Both use FIFO direct handoff to prevent barging and starvation.
// ==============================================================================

#ifndef SYNC_SYNC_H
#define SYNC_SYNC_H

#include <bootinfo.h>
#include <sched/task.h>


// ==============================================================================
// 0. MUTEX (NON-RECURSIVE, OWNERSHIP-CHECKED, TASK CONTEXT ONLY)
// ==============================================================================

typedef struct Mutex {
    int       locked;
    Task*     owner;
    WaitQueue waiters;
} Mutex;

void mutex_init(Mutex* m);
int  mutex_try_lock(Mutex* m);
void mutex_lock(Mutex* m);
void mutex_unlock(Mutex* m);


// ==============================================================================
// 1. COUNTING SEMAPHORE (sem_post() IS IRQ-SAFE; sem_wait() IS TASK CONTEXT)
// ==============================================================================

typedef struct Semaphore {
    UINT64    count;
    WaitQueue waiters;
} Semaphore;

void   sem_init(Semaphore* s, UINT64 initial_count);
int    sem_try_wait(Semaphore* s);
void   sem_wait(Semaphore* s);
void   sem_post(Semaphore* s);
UINT64 sem_get_count(const Semaphore* s);

#endif