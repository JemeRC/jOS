// File: ./user/hello.c
// ==============================================================================
// First freestanding C user-space ELF64 program for jOS (/bin/hello)
// ==============================================================================

#include "jos_user.h"

// Lives in .data (must start initialized to 40).
static int g_data_val = 40;

// Lives in .bss (must start zero-initialized by the ELF loader).
static int g_bss_val;
static char g_rbuf[64];

int alpha_v_smoke(void);
#if JOS_HARD_FLOAT
int hard_float_smoke(int child);
#endif

int main(int argc, char** argv) {
#if JOS_HARD_FLOAT
    int child = argc == 2 && !u_strcmp(argv[1], "--fp-child");
    int fp_status = hard_float_smoke(child);
    if (child || fp_status) return fp_status;
#endif
    if (g_data_val != 40) return 10;
    if (g_bss_val != 0)   return 11;

    g_data_val += 2;
    g_bss_val = 58;
    if (g_data_val + g_bss_val != 100) return 12;

    long pid = sys_getpid();
    if (pid < 2L) return 13;

    u_puts("[ELF] Hello from ");
    if (argc > 0 && argv && argv[0]) {
        u_puts(argv[0]);
    } else {
        u_puts("/bin/hello");
    }
    u_puts(" (pid=");
    u_put_u64((UINT64)pid);
    u_puts(", uptime=");
    u_put_u64((UINT64)sys_uptime_ms());
    u_puts(" ms)\n");

    sys_sleep_ms(10ULL);
    sys_yield();

    // Exercise VFS file round-trip purely from user mode.
    if (sys_mkdir("/elftest") != SYS_OK) return 20;

    long fd = sys_open("/elftest/msg.txt", SYS_O_RDWR | SYS_O_CREAT | SYS_O_EXCL);
    if (fd < 3L) return 21;

    const char payload[] = "jOS ELF64 VFS OK";
    UINT64 plen = (UINT64)(sizeof(payload) - 1U);
    if (sys_write((int)fd, payload, plen) != (long)plen) return 22;
    if (sys_seek((int)fd, 0L, SYS_SEEK_SET) != 0L)       return 23;
    if (sys_read((int)fd, g_rbuf, plen) != (long)plen)   return 24;

    for (UINT64 i = 0ULL; i < plen; i++) {
        if (g_rbuf[i] != payload[i]) return 25;
    }

    SysStat st;
    if (sys_stat("/elftest/msg.txt", &st) != SYS_OK || st.size != plen) {
        return 26;
    }

    if (sys_close((int)fd) != SYS_OK)             return 27;
    if (sys_unlink("/elftest/msg.txt") != SYS_OK) return 28;
    if (sys_unlink("/elftest") != SYS_OK)         return 29;

    int result = alpha_v_smoke();
    if (result) return result;
    u_puts("[OK] Alpha V user heap and pipe tests passed\n");
    return g_data_val + g_bss_val; // 100
}
