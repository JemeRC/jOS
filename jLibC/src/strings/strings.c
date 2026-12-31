// File: ./jLibC/src/strings/strings.c
// ==============================================================================
// jLibC POSIX strings.h Implementation
// ==============================================================================

#include <strings.h>
#include <ctype.h>

static int find_first_bit_u64(unsigned long long bits) {
    if (bits == 0ULL) {
        return 0;
    }
    int pos = 1;
    while ((bits & 1ULL) == 0ULL) {
        bits >>= 1;
        pos++;
    }
    return pos;
}

int strcasecmp(const char* a, const char* b) {
    while (*a != '\0' && *b != '\0') {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) {
            return ca - cb;
        }
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int strncasecmp(const char* a, const char* b, size_t limit) {
    for (size_t i = 0; i < limit; i++) {
        int ca = tolower((unsigned char)a[i]);
        int cb = tolower((unsigned char)b[i]);
        if (ca != cb) {
            return ca - cb;
        }
        if (ca == '\0') {
            return 0;
        }
    }
    return 0;
}

int ffs(int value) {
    return find_first_bit_u64((unsigned int)value);
}

int ffsl(long value) {
    return find_first_bit_u64((unsigned long)value);
}

int ffsll(long long value) {
    return find_first_bit_u64((unsigned long long)value);
}