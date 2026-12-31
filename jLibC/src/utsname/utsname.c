// File: ./jLibC/src/utsname/utsname.c
// ==============================================================================
// jLibC uname() Implementation
// ==============================================================================

#include <sys/utsname.h>
#include <errno.h>
#include <string.h>

#if defined(__x86_64__)
    #define JOS_ARCH_NAME "x86_64"
#elif defined(__aarch64__)
    #define JOS_ARCH_NAME "aarch64"
#elif defined(__riscv) && (__riscv_xlen == 64)
    #define JOS_ARCH_NAME "riscv64"
#else
    #define JOS_ARCH_NAME "unknown"
#endif

static void copy_field(char* dst, size_t cap, const char* src) {
    size_t len = strlen(src);
    if (len >= cap) {
        len = cap - 1U;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

int uname(struct utsname* out) {
    if (out == NULL) {
        errno = EFAULT;
        return -1;
    }
    memset(out, 0, sizeof(*out));
    copy_field(out->sysname,  sizeof(out->sysname),  "jOS");
    copy_field(out->nodename, sizeof(out->nodename), "jos");
    copy_field(out->release,  sizeof(out->release),  "0.1");
    copy_field(out->version,  sizeof(out->version),  "jOS-LP64");
    copy_field(out->machine,  sizeof(out->machine),  JOS_ARCH_NAME);
    return 0;
}