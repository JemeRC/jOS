#ifndef JOS_KLOG_H
#define JOS_KLOG_H

#include <bootinfo.h>
#include <stddef.h>

#define KLOG_RECORDS 64U
#define KLOG_LINE 192U
#define KLOG_CAPACITY (KLOG_RECORDS * KLOG_LINE)

typedef enum { LOG_DEBUG, LOG_INFO, LOG_WARN, LOG_ERROR, LOG_FATAL, LOG_LEVELS } LogLevel;

__attribute__((format(printf, 3, 4)))
void klog_write(LogLevel level, const char* module, const char* fmt, ...);
#define klog_debug(...) klog_write(LOG_DEBUG, __VA_ARGS__)
#define klog_info(...)  klog_write(LOG_INFO, __VA_ARGS__)
#define klog_warn(...)  klog_write(LOG_WARN, __VA_ARGS__)
#define klog_error(...) klog_write(LOG_ERROR, __VA_ARGS__)
#define klog_fatal(...) klog_write(LOG_FATAL, __VA_ARGS__)

// Only the console threshold changes. Records at all levels stay available.
int klog_set_level(LogLevel level);
size_t klog_snapshot(char* dst, size_t capacity, LogLevel minimum);
void klog_dump(LogLevel minimum, UINT32 last);
#endif
