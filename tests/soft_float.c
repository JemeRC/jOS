// Differential oracle uses the host's hardware and libm with dynamic rounding.
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <jos/soft_float.h>

typedef union { uint32_t bits; float value; } F32;
typedef union { uint64_t bits; double value; } F64;

static uint64_t sample(void) {
    static uint64_t state = 0xa53c9f829d0c1327ULL;
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

#define CHECK(T, actual, expected) do { \
    T result = { .bits = (actual) }, ref = { .value = (expected) }; \
    if (result.bits != ref.bits && !(isnan(result.value) && isnan(ref.value))) { \
        fprintf(stderr, "%s at sample %u mode %d: %llx vs %llx\n", #actual, i, modes[m], \
                (unsigned long long)result.bits, (unsigned long long)ref.bits); \
        return 1; \
    } \
} while (0)

int main(void) {
    const int modes[] = { FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO };
    const uint64_t edge[] = {0, 1, 0xfffffffffffffULL, 1ULL << 52, 1ULL << 63,
        0x7fefffffffffffffULL, 0x7ff0000000000000ULL, 0xfff0000000000000ULL,
        0x7ff8000000000000ULL, 0x3ff0000000000000ULL, 0x3ca0000000000000ULL,
        0x7f800000, 0xff800000, 0x80000000, 0x7f7fffff, 0x7fffff, 0x800000, 0x3f800000};
    const unsigned n = sizeof(edge) / sizeof(*edge);
    for (unsigned m = 0; m < 4; ++m) {
        if (fesetround(modes[m])) return 2;
        for (unsigned i = 0; i < 20000; ++i) {
            volatile F64 a = { .bits = i < n*n ? edge[i/n] : sample() };
            volatile F64 b = { .bits = i < n*n ? edge[i%n] : sample() };
            volatile F32 c = { .bits = (uint32_t)a.bits }, d = { .bits = (uint32_t)b.bits };
            CHECK(F64, jos_add64(a.bits, b.bits), a.value + b.value);
            CHECK(F64, jos_sub64(a.bits, b.bits), a.value - b.value);
            CHECK(F64, jos_mul64(a.bits, b.bits), a.value * b.value);
            CHECK(F64, jos_div64(a.bits, b.bits), a.value / b.value);
            CHECK(F64, jos_sqrt64(a.bits), sqrt(a.value));
            CHECK(F32, jos_add32(c.bits, d.bits), c.value + d.value);
            CHECK(F32, jos_sub32(c.bits, d.bits), c.value - d.value);
            CHECK(F32, jos_mul32(c.bits, d.bits), c.value * d.value);
            CHECK(F32, jos_div32(c.bits, d.bits), c.value / d.value);
            CHECK(F32, jos_sqrt32(c.bits), sqrtf(c.value));
        }
    }
    puts("800000 software FP comparisons passed");
}
