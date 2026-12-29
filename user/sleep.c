// Sleep for a whole number of seconds.
#include "jos_user.h"

int main(int argc, char** argv) {
    UINT64 seconds = 0;
    if (argc != 2 || !*argv[1]) goto usage;
    for (const char* p = argv[1]; *p; p++) {
        if (*p < '0' || *p > '9') goto usage;
        UINT32 digit = (UINT32)(*p - '0');
        if (seconds > ((~0ULL / 1000ULL) - digit) / 10ULL) goto usage;
        seconds = seconds * 10ULL + digit;
    }
    return sys_sleep_ms(seconds * 1000ULL) < 0;
usage:
    u_puts("usage: sleep <seconds>\n");
    return 1;
}
