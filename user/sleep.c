// File: ./user/sleep.c
// Sleep for a whole number of seconds.
#include <limits.h>
#include <unistd.h>

int main(int argc, char** argv) {
    unsigned int seconds = 0;
    if (argc != 2 || !*argv[1]) goto usage;

    for (const char* p = argv[1]; *p; p++) {
        if (*p < '0' || *p > '9') goto usage;
        unsigned int digit = (unsigned int)(*p - '0');
        if (seconds > (UINT_MAX - digit) / 10U) goto usage;
        seconds = seconds * 10U + digit;
    }

    return sleep(seconds) != 0 ? 1 : 0;

usage: {
    static const char msg[] = "usage: sleep <seconds>\n";
    ssize_t rc = write(STDERR_FILENO, msg, sizeof(msg) - 1U);
    (void)rc;
    return 1;
}
}