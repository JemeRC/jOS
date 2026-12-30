// File: ./jLibC/tests/math_bench.c
// ==============================================================================
// jLibC Math Differential Test & Micro-Benchmark Harness
// Built and run via `make math-bench` (or `make -C jLibC math-bench`).
// ==============================================================================

#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Host errno shim for jLibC math objects compiled with internal errno macro.
int *__jlibc_errno_location(void) {
    return &errno;
}

// jLibC prefixed symbols (compiled with -D<fn>=jlibc_<fn> into math-bench objects).
double   jlibc_sin(double);      double   jlibc_cos(double);      double   jlibc_tan(double);
double   jlibc_asin(double);     double   jlibc_acos(double);     double   jlibc_atan(double);
double   jlibc_atan2(double, double);
double   jlibc_sinh(double);     double   jlibc_cosh(double);     double   jlibc_tanh(double);
double   jlibc_asinh(double);    double   jlibc_acosh(double);    double   jlibc_atanh(double);
double   jlibc_exp(double);      double   jlibc_exp2(double);     double   jlibc_expm1(double);
double   jlibc_log(double);      double   jlibc_log10(double);    double   jlibc_log1p(double);
double   jlibc_log2(double);
double   jlibc_frexp(double, int*);
double   jlibc_ldexp(double, int);
int      jlibc_ilogb(double);
double   jlibc_logb(double);
double   jlibc_modf(double, double*);
double   jlibc_scalbn(double, int);
double   jlibc_scalbln(double, long int);
double   jlibc_fabs(double);     double   jlibc_sqrt(double);     double   jlibc_cbrt(double);
double   jlibc_hypot(double, double);
double   jlibc_pow(double, double);
double   jlibc_erf(double);      double   jlibc_erfc(double);
double   jlibc_lgamma(double);   double   jlibc_tgamma(double);
double   jlibc_ceil(double);     double   jlibc_floor(double);    double   jlibc_trunc(double);
float    jlibc_roundf(float);
double   jlibc_round(double);    double   jlibc_rint(double);
double   jlibc_fmod(double, double);
double   jlibc_remainder(double, double);
double   jlibc_remquo(double, double, int*);
double   jlibc_copysign(double, double);
double   jlibc_nan(const char*);
double   jlibc_nextafter(double, double);
double   jlibc_fdim(double, double);
double   jlibc_fmax(double, double);
double   jlibc_fmin(double, double);
double   jlibc_fma(double, double, double);
double   jlibc_j0(double);       double   jlibc_j1(double);       double   jlibc_jn(int, double);
double   jlibc_y0(double);       double   jlibc_y1(double);       double   jlibc_yn(int, double);

// System libm prototypes (avoid macro collision)
extern double (sin)(double);
extern double (cos)(double);
extern double (tan)(double);
extern double (asin)(double);
extern double (acos)(double);
extern double (atan)(double);
extern double (atan2)(double, double);
extern double (sinh)(double);
extern double (cosh)(double);
extern double (tanh)(double);
extern double (asinh)(double);
extern double (acosh)(double);
extern double (atanh)(double);
extern double (exp)(double);
extern double (exp2)(double);
extern double (expm1)(double);
extern double (log)(double);
extern double (log10)(double);
extern double (log1p)(double);
extern double (log2)(double);
extern double (sqrt)(double);
extern double (cbrt)(double);
extern double (hypot)(double, double);
extern double (pow)(double, double);
extern double (erf)(double);
extern double (erfc)(double);
extern double (lgamma)(double);
extern double (tgamma)(double);
extern double (ceil)(double);
extern double (floor)(double);
extern double (trunc)(double);
extern double (round)(double);
extern double (rint)(double);
extern double (fmod)(double, double);
extern double (remainder)(double, double);
extern double (copysign)(double, double);
extern double (nextafter)(double, double);
extern double (fdim)(double, double);
extern double (fmax)(double, double);
extern double (fmin)(double, double);
extern double (fma)(double, double, double);
extern double (j0)(double);
extern double (j1)(double);
extern double (y0)(double);
extern double (y1)(double);

static inline uint64_t f64_u64(double x) {
    union { double d; uint64_t u; } v = { .d = x };
    return v.u;
}
static inline double u64_f64(uint64_t u) {
    union { uint64_t u; double d; } v = { .u = u };
    return v.d;
}
static inline int is_nan_u64(uint64_t u) {
    return (u & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL &&
           (u & 0x000FFFFFFFFFFFFFULL) != 0ULL;
}
static inline int is_inf_u64(uint64_t u) {
    return (u & 0x7FFFFFFFFFFFFFFFULL) == 0x7FF0000000000000ULL;
}

static uint64_t ulp_diff_f64(double a, double b) {
    uint64_t ua = f64_u64(a), ub = f64_u64(b);
    if (is_nan_u64(ua) || is_nan_u64(ub)) return is_nan_u64(ua) && is_nan_u64(ub) ? 0ULL : UINT64_MAX;
    if (a == b) return 0ULL;
    if (is_inf_u64(ua) || is_inf_u64(ub)) return UINT64_MAX;
    // Unsigned ordered keys avoid signed subtraction overflow across zero.
    const uint64_t sign = 1ULL << 63;
    uint64_t sa = (ua & sign) ? 0ULL - ua : ua + sign;
    uint64_t sb = (ub & sign) ? 0ULL - ub : ub + sign;
    return sa > sb ? sa - sb : sb - sa;
}

static uint64_t xorshift64(uint64_t* s) {
    uint64_t x = *s;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return *s = x;
}

static double rand_range(uint64_t* s, double lo, double hi) {
    double u = (double)(xorshift64(s) >> 11) * 0x1.0p-53;
    return lo + (hi - lo) * u;
}

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

typedef double (*fn1_t)(double);

static volatile double sink_d = 0.0;
static int total_failures = 0;

static void bench_unary(const char* name, fn1_t jfn, fn1_t rfn,
                        double lo, double hi, int include_large_trig, int n_samples) {
    uint64_t rng = 0x9E3779B97F4A7C15ULL;
    const double specials[] = {
        0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 2.0, -2.0,
        0x1.0p-54, -0x1.0p-54, 0x1.0p-1074, -0x1.0p-1074,
        1e300, -1e300,
        u64_f64(0x7FF0000000000000ULL), u64_f64(0xFFF0000000000000ULL),
        u64_f64(0x7FF8000000000000ULL)
    };
    int n_spec = (int)(sizeof(specials) / sizeof(specials[0]));

    uint64_t max_ulp = 0;
    int mismatches = 0;
    int huge_mismatches = 0;
    uint64_t limit = 16;
    if (!strcmp(name, "tgamma")) limit = 512;
    if (!strcmp(name, "lgamma")) limit = 65536;
    if (!strcmp(name, "j0") || !strcmp(name, "j1") ||
        !strcmp(name, "y0") || !strcmp(name, "y1")) limit = 16384;

    for (int i = 0; i < n_spec; ++i) {
        double x = specials[i];
        int is_huge = (x > 1e14 || x < -1e14) && !is_inf_u64(f64_u64(x)) && !is_nan_u64(f64_u64(x));
        errno = 0; double jv = jfn(x); int je = errno;
        errno = 0; double rv = rfn(x); int re = errno;
        uint64_t uj = f64_u64(jv), ur = f64_u64(rv);
        int ok = 1;
        if (is_nan_u64(uj) != is_nan_u64(ur)) ok = 0;
        else if (!is_nan_u64(uj)) {
            if (is_inf_u64(uj) != is_inf_u64(ur)) ok = 0;
            else if ((jv == 0.0 && rv == 0.0) && ((uj >> 63) != (ur >> 63))) ok = 0;
            else if (ulp_diff_f64(jv, rv) > 64) ok = 0;
        }
        if (!ok) {
            if (is_huge) {
                ++huge_mismatches;
            } else {
                ++mismatches;
                if (mismatches <= 3) {
                    printf("  [SPEC MISMATCH] %-8s x=%g (0x%016llx): jLibC=%g (0x%016llx, err=%d) vs libm=%g (0x%016llx, err=%d)\n",
                           name, x, (unsigned long long)f64_u64(x),
                           jv, (unsigned long long)uj, je, rv, (unsigned long long)ur, re);
                }
            }
        }
    }

    double* xs = (double*)malloc((size_t)n_samples * sizeof(double));
    if (!xs) {
        fprintf(stderr, "malloc failed for %s\n", name);
        ++total_failures;
        return;
    }

    for (int i = 0; i < n_samples; ++i) {
        double x = rand_range(&rng, lo, hi);
        if (include_large_trig && (i % 64 == 0)) {
            x = (i % 128 == 0) ? 1e12 : -1e15;
        }
        xs[i] = x;
        double jv = jfn(x);
        double rv = rfn(x);
        uint64_t d = ulp_diff_f64(jv, rv);
        if (d != UINT64_MAX && d > max_ulp) max_ulp = d;
        if (d > limit) {
            ++mismatches;
            if (mismatches <= 3) {
                printf("  [RAND MISMATCH] %-8s x=%g: jLibC=%g vs libm=%g (ulp=%llu)\n",
                       name, x, jv, rv, (unsigned long long)d);
            }
        }
    }

    const int reps = 4;
    double t0 = now_ns();
    double acc = 0.0;
    for (int r = 0; r < reps; ++r) {
        for (int i = 0; i < n_samples; ++i) acc += jfn(xs[i]);
    }
    double tj = (now_ns() - t0) / (double)(reps * n_samples);
    sink_d = acc;

    t0 = now_ns();
    acc = 0.0;
    for (int r = 0; r < reps; ++r) {
        for (int i = 0; i < n_samples; ++i) acc += rfn(xs[i]);
    }
    double tr = (now_ns() - t0) / (double)(reps * n_samples);
    sink_d += acc;

    free(xs);

    total_failures += mismatches + huge_mismatches;

    double ratio = (tr > 0.0) ? (tj / tr) : 0.0;
    if (max_ulp == UINT64_MAX) {
        printf("%-10s | range=[%8.2g, %8.2g] | max_ulp=  NaN/INF | jLibC=%7.2f ns | libm=%7.2f ns | %5.2fx | mis=%d (huge=%d)\n",
               name, lo, hi, tj, tr, ratio, mismatches, huge_mismatches);
    } else {
        printf("%-10s | range=[%8.2g, %8.2g] | max_ulp=%9llu | jLibC=%7.2f ns | libm=%7.2f ns | %5.2fx | mis=%d (huge=%d)\n",
               name, lo, hi, (unsigned long long)max_ulp, tj, tr, ratio, mismatches, huge_mismatches);
    }
}

static void regression_checks(void) {
    int failures = 0;
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "math regression: %s\n", #expr); ++failures; \
} } while (0)
    const double tiny = 0x1p-1074;
    CHECK(jlibc_j1(5.0) < 0 && jlibc_j1(-5.0) == -jlibc_j1(5.0));
    CHECK(jlibc_jn(-1, 5.0) == -jlibc_j1(5.0));
    CHECK(jlibc_jn(-2147483647 - 1, 1.0) == 0.0);
    CHECK(ulp_diff_f64(jlibc_y1(0x1p-1022), y1(0x1p-1022)) <= 2);
    CHECK(f64_u64(jlibc_round(-0x1.fffffffffffffp-2)) == (1ULL << 63));
    CHECK(jlibc_roundf(0x1.fffffep-2f) == 0.0f);
    CHECK(jlibc_round(-0.5) == -1 && jlibc_round(0.5) == 1);
    CHECK(jlibc_pow(-3.0, 5.0) == -243.0 && jlibc_pow(-3.0, 4.0) == 81.0);
    CHECK(jlibc_pow(0x1p+520, -2.0) == 0x1p-1040);
    CHECK(f64_u64(jlibc_pow(-0.0, 3.0)) == (1ULL << 63));
    CHECK(jlibc_pow(9.0, 0.5) == 3.0);
    errno = 0;
    CHECK(is_nan_u64(f64_u64(jlibc_pow(-2.0, 0.5))) && errno == EDOM);
    errno = 0;
    CHECK(is_inf_u64(f64_u64(jlibc_pow(1e300, 2.0))) && errno == ERANGE);
    for (int i = 1; i < 32; ++i) {
        for (int j = 1; j < 32; ++j) {
            double a = i * tiny, b = j * tiny;
            CHECK(jlibc_fmod(a, b) == fmod(a, b));
            CHECK(jlibc_remainder(a, b) == remainder(a, b));
            CHECK(jlibc_fmod(1.0, b) == fmod(1.0, b));
        }
    }

    uint64_t rng = 0x748D385EF00DCAFEULL;
    for (int e = 0; e < 2047; ++e) {
        double x = u64_f64(((uint64_t)e << 52) | (xorshift64(&rng) & 0xfffffffffffffULL));
        if (e & 1) x = -x;
        CHECK(ulp_diff_f64(jlibc_sin(x), sin(x)) <= 4);
        CHECK(ulp_diff_f64(jlibc_cos(x), cos(x)) <= 4);
        CHECK(ulp_diff_f64(jlibc_tan(x), tan(x)) <= 6);
        CHECK(ulp_diff_f64(jlibc_cbrt(x), cbrt(x)) <= 5);
        CHECK(ulp_diff_f64(jlibc_hypot(x, x / 3.0), hypot(x, x / 3.0)) <= 2);
    }
#undef CHECK
    total_failures += failures;
    printf("Edge cases and exponent sweep: mismatches=%d\n", failures);
}

int main(void) {
    regression_checks();
    const int N = 20000;
    printf("jLibC math differential + timing harness (N=%d samples/fn, ratio=jLibC/libm, lower=faster)\n", N);
    printf("----------------------------------------------------------------------------------------------------\n");

    bench_unary("sin",     jlibc_sin,     sin,     -6.2831853, 6.2831853, 1, N);
    bench_unary("cos",     jlibc_cos,     cos,     -6.2831853, 6.2831853, 1, N);
    bench_unary("tan",     jlibc_tan,     tan,     -1.5,       1.5,       0, N);
    bench_unary("asin",    jlibc_asin,    asin,    -1.0,       1.0,       0, N);
    bench_unary("acos",    jlibc_acos,    acos,    -1.0,       1.0,       0, N);
    bench_unary("atan",    jlibc_atan,    atan,    -100.0,     100.0,     0, N);

    bench_unary("sinh",    jlibc_sinh,    sinh,    -20.0,      20.0,      0, N);
    bench_unary("cosh",    jlibc_cosh,    cosh,    -20.0,      20.0,      0, N);
    bench_unary("tanh",    jlibc_tanh,    tanh,    -20.0,      20.0,      0, N);
    bench_unary("asinh",   jlibc_asinh,   asinh,   -100.0,     100.0,     0, N);
    bench_unary("acosh",   jlibc_acosh,   acosh,    1.0,       100.0,     0, N);
    bench_unary("atanh",   jlibc_atanh,   atanh,   -0.999,     0.999,     0, N);

    bench_unary("exp",     jlibc_exp,     exp,     -100.0,     100.0,     0, N);
    bench_unary("exp2",    jlibc_exp2,    exp2,    -100.0,     100.0,     0, N);
    bench_unary("expm1",   jlibc_expm1,   expm1,   -2.0,       2.0,       0, N);
    bench_unary("log",     jlibc_log,     log,      1e-12,     1e12,      0, N);
    bench_unary("log10",   jlibc_log10,   log10,    1e-12,     1e12,      0, N);
    bench_unary("log1p",   jlibc_log1p,   log1p,   -0.9,       10.0,      0, N);
    bench_unary("log2",    jlibc_log2,    log2,     1e-12,     1e12,      0, N);

    bench_unary("sqrt",    jlibc_sqrt,    sqrt,      0.0,       1e12,      0, N);
    bench_unary("cbrt",    jlibc_cbrt,    cbrt,    -1e12,      1e12,      0, N);
    bench_unary("erf",     jlibc_erf,     erf,     -5.0,       5.0,       0, N);
    bench_unary("erfc",    jlibc_erfc,    erfc,    -5.0,       20.0,      0, N);
    bench_unary("lgamma",  jlibc_lgamma,  lgamma,   0.1,       50.0,      0, N);
    bench_unary("tgamma",  jlibc_tgamma,  tgamma,   0.1,       20.0,      0, N);

    bench_unary("ceil",    jlibc_ceil,    ceil,    -1e6,       1e6,       0, N);
    bench_unary("floor",   jlibc_floor,   floor,   -1e6,       1e6,       0, N);
    bench_unary("trunc",   jlibc_trunc,   trunc,   -1e6,       1e6,       0, N);
    bench_unary("round",   jlibc_round,   round,   -1e6,       1e6,       0, N);
    bench_unary("rint",    jlibc_rint,    rint,    -1e6,       1e6,       0, N);

    bench_unary("j0",      jlibc_j0,      j0,       0.0,       50.0,      0, N/4);
    bench_unary("j1",      jlibc_j1,      j1,       0.0,       50.0,      0, N/4);
    bench_unary("y0",      jlibc_y0,      y0,       0.1,       50.0,      0, N/4);
    bench_unary("y1",      jlibc_y1,      y1,       0.1,       50.0,      0, N/4);

    uint64_t rng = 0x123456789ABCDEF0ULL;
    int bin_mis = 0;
    for (int i = 0; i < 5000; ++i) {
        double a = rand_range(&rng, -10.0, 10.0);
        double b = rand_range(&rng, -5.0, 5.0);
        if (ulp_diff_f64(jlibc_hypot(a, b), hypot(a, b)) > 8) ++bin_mis;
        if (a > 0.0 && ulp_diff_f64(jlibc_pow(a, b), pow(a, b)) > 64) ++bin_mis;
        if (b != 0.0 && ulp_diff_f64(jlibc_fmod(a, b), fmod(a, b)) > 4) ++bin_mis;
        if (b != 0.0 && ulp_diff_f64(jlibc_remainder(a, b), remainder(a, b)) > 4) ++bin_mis;
        if (f64_u64(jlibc_copysign(a, b)) != f64_u64(copysign(a, b))) ++bin_mis;
        if (a != b && f64_u64(jlibc_nextafter(a, b)) != f64_u64(nextafter(a, b))) ++bin_mis;
        if (ulp_diff_f64(jlibc_fdim(a, b), fdim(a, b)) > 2) ++bin_mis;
        if (f64_u64(jlibc_fmax(a, b)) != f64_u64(fmax(a, b))) ++bin_mis;
        if (f64_u64(jlibc_fmin(a, b)) != f64_u64(fmin(a, b))) ++bin_mis;
    }
    total_failures += bin_mis;
    printf("Binary checks (5000x9): mismatches=%d\n", bin_mis);
    printf("sink=%g\n", sink_d);
    return (total_failures == 0) ? 0 : 1;
}
