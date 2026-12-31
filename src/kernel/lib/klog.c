// File: ./src/kernel/lib/klog.c
#include <lib/klog.h>
#include <lib/kprintf.h>
#include <lib/console.h>
#include <lib/string.h>
#include <arch/cpu.h>
#include <arch/time.h>

#ifndef KLOG_COLOR
#define KLOG_COLOR 1
#endif

typedef struct {
    LogLevel level;
    UINT32 length;
#if KLOG_COLOR
    UINT8 ts_end;
    UINT8 lvl_end;
    UINT8 mod_end;
#endif
    char line[KLOG_LINE];
} Record;

// Single CPU. Writers publish whole lines with local interrupts masked.
// Independent of the heap, VFS and scheduler, including during early boot.
static Record ring[KLOG_RECORDS];
static UINT64 sequence;
static LogLevel threshold = LOG_INFO;
static const char* const names[] = { "DEBUG", "INFO", "WARN", "ERROR", "FATAL" };

#if KLOG_COLOR
static const char* const level_ansi[] = {
    "\033[94m",       // DEBUG: bright blue
    "\033[92m",       // INFO:  bright green
    "\033[1;93m",     // WARN:  bold bright yellow
    "\033[1;91m",     // ERROR: bold bright red
    "\033[1;37;41m"   // FATAL: bold white on red background
};

static const char* const msg_ansi[] = {
    "\033[90m",       // DEBUG: dim gray
    "",               // INFO:  default white
    "\033[93m",       // WARN:  bright yellow
    "\033[91m",       // ERROR: bright red
    "\033[1;91m"      // FATAL: bold bright red
};

static void append_bytes(char* dst, size_t cap, size_t* pos, const char* src, size_t len) {
    if (!len || *pos + 1 >= cap) return;
    size_t avail = cap - 1 - *pos;
    if (len > avail) len = avail;
    memcpy(dst + *pos, src, len);
    *pos += len;
}

static void append_str(char* dst, size_t cap, size_t* pos, const char* s) {
    while (*s && *pos + 1 < cap) {
        dst[(*pos)++] = *s++;
    }
}

static void emit_record(const Record* r) {
    size_t body = r->length;
    if (body > 0 && r->line[body - 1] == '\n') body--;

    size_t ts_end  = r->ts_end  <= body ? r->ts_end  : body;
    size_t lvl_end = r->lvl_end <= body ? r->lvl_end : body;
    size_t mod_end = r->mod_end <= body ? r->mod_end : body;
    if (lvl_end < ts_end) lvl_end = ts_end;
    if (mod_end < lvl_end) mod_end = lvl_end;

    char out[KLOG_LINE + 64U];
    size_t pos = 0;

    append_str(out, sizeof(out), &pos, "\033[90m");
    append_bytes(out, sizeof(out), &pos, r->line, ts_end);
    append_str(out, sizeof(out), &pos, "\033[0m");

    size_t p = ts_end;
    if (p < lvl_end && r->line[p] == ' ') {
        append_bytes(out, sizeof(out), &pos, " ", 1);
        p++;
    }
    if (p < lvl_end) {
        append_str(out, sizeof(out), &pos, level_ansi[r->level]);
        append_bytes(out, sizeof(out), &pos, r->line + p, lvl_end - p);
        append_str(out, sizeof(out), &pos, "\033[0m");
    }

    p = lvl_end;
    if (p < mod_end && r->line[p] == ' ') {
        append_bytes(out, sizeof(out), &pos, " ", 1);
        p++;
    }
    if (p < mod_end) {
        append_str(out, sizeof(out), &pos, (r->level == LOG_DEBUG) ? "\033[36m" : "\033[96m");
        append_bytes(out, sizeof(out), &pos, r->line + p, mod_end - p);
        append_str(out, sizeof(out), &pos, "\033[0m");
    }

    p = mod_end;
    if (p < body && r->line[p] == ' ') {
        append_bytes(out, sizeof(out), &pos, " ", 1);
        p++;
    }
    if (p < body) {
        const char* msg_col = msg_ansi[r->level];
        if (msg_col[0]) append_str(out, sizeof(out), &pos, msg_col);
        append_bytes(out, sizeof(out), &pos, r->line + p, body - p);
        if (msg_col[0]) append_str(out, sizeof(out), &pos, "\033[0m");
    }

    append_bytes(out, sizeof(out), &pos, "\n", 1);
    out[pos] = '\0';
    console_puts(out);
}
#else
static void emit_record(const Record* r) {
    console_puts(r->line);
}
#endif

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
    size_t n = kformat(r->line, KLOG_LINE - 1, "[%llu ms]", time_get_ms());
#if KLOG_COLOR
    r->ts_end = (UINT8)n;
#endif
    n += kformat(r->line + n, KLOG_LINE - 1 - n, " [%s]", names[level]);
#if KLOG_COLOR
    r->lvl_end = (UINT8)n;
#endif
    n += kformat(r->line + n, KLOG_LINE - 1 - n, " [%s]", module ? module : "kernel");
#if KLOG_COLOR
    r->mod_end = (UINT8)n;
#endif
    if (n < KLOG_LINE - 1) r->line[n++] = ' ';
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
    if (level >= threshold) emit_record(r);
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
            emit_record(r);
        arch_irq_restore(flags);
    }
}