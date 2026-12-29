// File: ./jLibC/src/stdlib/algo.c
// ==============================================================================
// jLibC Arithmetic, Searching, Sorting and PRNG Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements abs/labs/llabs, div/ldiv/lldiv, overflow-safe
//              bsearch(), iterative O(n log n) heapsort qsort() with O(1) stack
//              usage, and a 64-bit LCG rand()/srand() generator.
// ==============================================================================

#include <stdlib.h>

#include <stdint.h>
#include <string.h>

// ==============================================================================
// 0. INTEGER ARITHMETIC
// ==============================================================================

int abs(int j) {
    return (j < 0) ? -j : j;
}

long labs(long j) {
    return (j < 0L) ? -j : j;
}

long long llabs(long long j) {
    return (j < 0LL) ? -j : j;
}

div_t div(int numer, int denom) {
    div_t r = { .quot = numer / denom, .rem = numer % denom };
    return r;
}

ldiv_t ldiv(long numer, long denom) {
    ldiv_t r = { .quot = numer / denom, .rem = numer % denom };
    return r;
}

lldiv_t lldiv(long long numer, long long denom) {
    lldiv_t r = { .quot = numer / denom, .rem = numer % denom };
    return r;
}


// ==============================================================================
// 1. SEARCHING & SORTING
// ==============================================================================

void* bsearch(const void* key, const void* base, size_t nmemb, size_t size,
              int (*compar)(const void*, const void*)) {
    if (key == NULL || base == NULL || compar == NULL ||
        nmemb == 0U || size == 0U) {
        return NULL;
    }

    const unsigned char* arr = (const unsigned char*)base;
    size_t               lo  = 0U;
    size_t               hi  = nmemb;

    while (lo < hi) {
        size_t               mid  = lo + ((hi - lo) / 2U);
        const unsigned char* elem = arr + (mid * size);
        int                  cmp  = compar(key, elem);

        if (cmp < 0) {
            hi = mid;
        } else if (cmp > 0) {
            lo = mid + 1U;
        } else {
            return (void*)(uintptr_t)elem;
        }
    }
    return NULL;
}

static void swap_bytes(unsigned char* a, unsigned char* b, size_t size) {
    if (a == b) {
        return;
    }

    unsigned char tmp[32];
    while (size > 0U) {
        size_t chunk = (size < sizeof(tmp)) ? size : sizeof(tmp);
        memcpy(tmp, a, chunk);
        memcpy(a, b, chunk);
        memcpy(b, tmp, chunk);
        a    += chunk;
        b    += chunk;
        size -= chunk;
    }
}

static void sift_down(unsigned char* arr, size_t root, size_t count,
                      size_t size, int (*compar)(const void*, const void*)) {
    size_t half = count / 2U;
    while (root < half) {
        size_t child = (2U * root) + 1U;
        size_t right = child + 1U;

        if (right < count &&
            compar(arr + (child * size), arr + (right * size)) < 0) {
            child = right;
        }
        if (compar(arr + (root * size), arr + (child * size)) >= 0) {
            break;
        }
        swap_bytes(arr + (root * size), arr + (child * size), size);
        root = child;
    }
}

void qsort(void* base, size_t nmemb, size_t size,
           int (*compar)(const void*, const void*)) {
    if (base == NULL || compar == NULL || nmemb < 2U || size == 0U) {
        return;
    }

    unsigned char* arr = (unsigned char*)base;

    // 1. Build max-heap bottom-up.
    for (size_t i = nmemb / 2U; i > 0U; i--) {
        sift_down(arr, i - 1U, nmemb, size, compar);
    }

    // 2. Repeatedly move the largest element to the end and restore heap order.
    for (size_t end = nmemb - 1U; end > 0U; end--) {
        swap_bytes(arr, arr + (end * size), size);
        sift_down(arr, 0U, end, size, compar);
    }
}


// ==============================================================================
// 2. PSEUDO-RANDOM NUMBER GENERATION
// ==============================================================================

static uint64_t g_rand_state = 1ULL;

void srand(unsigned int seed) {
    g_rand_state = (uint64_t)seed;
}

int rand(void) {
    g_rand_state = (g_rand_state * 6364136223846793005ULL) + 1ULL;
    return (int)((g_rand_state >> 33) & (uint64_t)RAND_MAX);
}