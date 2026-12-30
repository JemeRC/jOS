#include <lib/klog.h>
#include <lib/kprintf.h>
#include <lib/console.h>
#include <lib/string.h>
#include <arch/cpu.h>
#include <arch/time.h>

typedef struct {
    LogLevel level;
    UINT32 length;
    char line[KLOG_LINE];
} Record;

// Single CPU. Writers publish whole lines with local interrupts masked.
// Independent of the heap, VFS and scheduler, including during early boot.
static Record ring[KLOG_RECORDS];
static UINT64 sequence;
static LogLevel threshold = LOG_INFO;
static const char* const names[] = { "DEBUG", "INFO", "WARN", "ERROR", "FATAL" };

int klog_set_level(LogLevel level) {
    if ((unsigned)level >= LOG_LEVELS) return 0;
    UINT64 flags = arch_irq_save();
    threshold = level;
    arch_irq_restore(flags);
    return 1;
}

void klog_write(LogLevel level, const char* module, const char* fmt, ...) {
    if ((unsigned)level >= LOG_LEVELS || !fmt) return;
    UINT64 flags = arch_irq_save();
    Record* r = &ring[sequence % KLOG_RECORDS];
    size_t n = kformat(r->line, KLOG_LINE - 1, "[%llu ms] [%s] [%s] ",
                       time_get_ms(), names[level], module ? module : "kernel");
    va_list ap;
    va_start(ap, fmt);
    n += kvformat(r->line + n, KLOG_LINE - 1 - n, fmt, ap);
    va_end(ap);
    while (n && (r->line[n-1] == '\n' || r->line[n-1] == '\r')) n--;
    for (size_t i = 0; i < n; i++)
        if ((UINT8)r->line[i] < 32) r->line[i] = ' ';
    r->line[n++] = '\n';
    r->line[n] = 0;
    r->length = (UINT32)n;
    r->level = level;
    sequence++;
    if (level >= threshold) console_puts(r->line);
    arch_irq_restore(flags);
}

size_t klog_snapshot(char* dst, size_t capacity, LogLevel minimum) {
    if (!dst || (unsigned)minimum >= LOG_LEVELS) return 0;
    UINT64 flags = arch_irq_save();
    size_t used = 0;
    for (UINT64 i = sequence > KLOG_RECORDS ? sequence - KLOG_RECORDS : 0; i < sequence; i++) {
        const Record* r = &ring[i % KLOG_RECORDS];
        if (r->level < minimum) continue;
        if (r->length > capacity - used) break;
        memcpy(dst + used, r->line, r->length);
        used += r->length;
    }
    arch_irq_restore(flags);
    return used;
}

void klog_dump(LogLevel minimum, UINT32 last) {
    if (last > KLOG_RECORDS) last = KLOG_RECORDS;
    UINT64 flags = arch_irq_save();
    UINT64 end = sequence;
    arch_irq_restore(flags);
    for (UINT64 i = end > last ? end - last : 0; i < end; i++) {
        flags = arch_irq_save();
        const Record* r = &ring[i % KLOG_RECORDS];
        if (sequence - i <= KLOG_RECORDS && r->level >= minimum)
            console_puts(r->line);
        arch_irq_restore(flags);
    }
}
