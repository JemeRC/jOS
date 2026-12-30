// File: ./user/hello.c
// ==============================================================================
// First freestanding C user-space ELF64 program for jOS (/bin/hello)
// ==============================================================================

#include "jos_user.h"
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Lives in .data (must start initialized to 40).
static int g_data_val = 40;

// Lives in .bss (must start zero-initialized by the ELF loader).
static int g_bss_val;
static char g_rbuf[64];

int alpha_v_smoke(void);

int main(int argc, char** argv) {
    if (g_data_val != 40) return 10;
    if (g_bss_val != 0)   return 11;

    g_data_val += 2;
    g_bss_val = 58;
    if (g_data_val + g_bss_val != 100) return 12;

    pid_t pid = getpid();
    if (pid < 2) return 13;

    const char* prog = (argc > 0 && argv && argv[0]) ? argv[0] : "/bin/hello";
    printf("[ELF] Hello from %s (pid=%llu, uptime=%llu ms)\n",
           prog,
           (unsigned long long)pid,
           (unsigned long long)sys_uptime_ms());
    (void)fflush(stdout);

    sys_sleep_ms(10ULL);
    sys_yield();

    // Exercise VFS file round-trip purely from user mode.
    if (mkdir("/elftest", 0755) != 0) return 20;

    int fd = open("/elftest/msg.txt", O_RDWR | O_CREAT | O_EXCL, 0644);
    if (fd < 3) return 21;

    const char payload[] = "jOS ELF64 VFS OK";
    size_t plen = sizeof(payload) - 1U;
    if (write(fd, payload, plen) != (ssize_t)plen) return 22;
    if (lseek(fd, 0, SEEK_SET) != 0)               return 23;
    if (read(fd, g_rbuf, plen) != (ssize_t)plen)   return 24;
    if (memcmp(g_rbuf, payload, plen) != 0)        return 25;

    struct stat st;
    if (stat("/elftest/msg.txt", &st) != 0 || st.st_size != (off_t)plen) {
        return 26;
    }

    if (close(fd) != 0)                  return 27;
    if (unlink("/elftest/msg.txt") != 0) return 28;
    if (rmdir("/elftest") != 0)          return 29;

    int result = alpha_v_smoke();
    if (result) return result;

    puts("[OK] Alpha V user heap and pipe tests passed");
    (void)fflush(stdout);
    return g_data_val + g_bss_val; // 100
}