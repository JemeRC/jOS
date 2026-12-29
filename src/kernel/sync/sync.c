// File: ./src/kernel/sync/sync.c
// ==============================================================================
// jOS Kernel Synchronization Primitives Implementation
// Target:      Architecture-agnostic (Kernel, UP with IRQ-masked critical paths)
// Description: Implements ownership-checked Mutex and counting Semaphore using
//              direct FIFO handoff so woken waiters never lose their slot to
//              newly arriving tasks.
// ==============================================================================

#include <sync/sync.h>
#include <arch/cpu.h>
#include <lib/panic.h>


// ==============================================================================
// 0. MUTEX
// ==============================================================================

void mutex_init(Mutex* m) {
    if (!m) return;
    UINT64 flags = arch_irq_save();
    m->locked = 0;
    m->owner  = 0;
    wq_init(&m->waiters);
    arch_irq_restore(flags);
}

int mutex_try_lock(Mutex* m) {
    if (!m) return 0;
    UINT64 flags = arch_irq_save();
    if (!m->locked) {
        m->locked = 1;
        m->owner  = task_current();
        arch_irq_restore(flags);
        return 1;
    }
    arch_irq_restore(flags);
    return 0;
}

void mutex_lock(Mutex* m) {
    if (!m) return;
    UINT64 flags = arch_irq_save();
    Task* self   = task_current();

    if (!m->locked) {
        m->locked = 1;
        m->owner  = self;
        arch_irq_restore(flags);
        return;
    }

    if (m->owner == self) {
        PANIC("SYNC: recursive mutex_lock detected on task '%s'",
              (self && self->name) ? self->name : "early");
    }
    if (!sched_is_ready()) {
        PANIC("SYNC: mutex contention before sched_init");
    }

    // Direct handoff in mutex_unlock() keeps m->locked == 1 and transfers
    // m->owner = self before waking us up.
    wq_wait_locked(&m->waiters);

    if (!m->locked || m->owner != self) {
        PANIC("SYNC: mutex handoff invariant broken on task '%s'",
              (self && self->name) ? self->name : "?");
    }
    arch_irq_restore(flags);
}

void mutex_unlock(Mutex* m) {
    if (!m) return;
    UINT64 flags = arch_irq_save();
    Task* self   = task_current();

    if (!m->locked) {
        PANIC("SYNC: mutex_unlock called on unlocked mutex");
    }
    if (m->owner != self) {
        PANIC("SYNC: mutex_unlock called by non-owner task '%s'",
              (self && self->name) ? self->name : "early");
    }

    Task* next = wq_wake_one_locked(&m->waiters);
    if (next != 0) {
        // Transfer ownership directly to the woken waiter (m->locked stays 1).
        m->owner = next;
    } else {
        m->owner  = 0;
        m->locked = 0;
    }
    arch_irq_restore(flags);
}


// ==============================================================================
// 1. COUNTING SEMAPHORE
// ==============================================================================

void sem_init(Semaphore* s, UINT64 initial_count) {
    if (!s) return;
    UINT64 flags = arch_irq_save();
    s->count = initial_count;
    wq_init(&s->waiters);
    arch_irq_restore(flags);
}

int sem_try_wait(Semaphore* s) {
    if (!s) return 0;
    UINT64 flags = arch_irq_save();
    if (s->count > 0ULL) {
        s->count--;
        arch_irq_restore(flags);
        return 1;
    }
    arch_irq_restore(flags);
    return 0;
}

void sem_wait(Semaphore* s) {
    if (!s) return;
    UINT64 flags = arch_irq_save();

    if (s->count > 0ULL) {
        s->count--;
        arch_irq_restore(flags);
        return;
    }
    if (!sched_is_ready()) {
        PANIC("SYNC: sem_wait blocked before sched_init");
    }

    // Permit is transferred directly by sem_post() without incrementing count.
    wq_wait_locked(&s->waiters);
    arch_irq_restore(flags);
}

// IRQ-safe: never sleeps or switches stacks, only wakes a waiter or increments count.
void sem_post(Semaphore* s) {
    if (!s) return;
    UINT64 flags = arch_irq_save();

    if (wq_wake_one_locked(&s->waiters) == 0) {
        if (s->count == 0xFFFFFFFFFFFFFFFFULL) {
            PANIC("SYNC: semaphore count overflow");
        }
        s->count++;
    }
    arch_irq_restore(flags);
}

UINT64 sem_get_count(const Semaphore* s) {
    if (!s) return 0ULL;
    UINT64 flags = arch_irq_save();
    UINT64 c     = s->count;
    arch_irq_restore(flags);
    return c;
}