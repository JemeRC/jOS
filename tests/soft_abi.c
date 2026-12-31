#include <fenv.h>
#include <float.h>
#include <stdint.h>
#include <jos/soft_float.h>

double __adddf3(double, double);
double __divdf3(double, double);
float __mulsf3(float, float);
double __extendsfdf2(float);
float __truncdfsf2(double);
double __floatdidf(int64_t);
float __floatundisf(uint64_t);
int64_t __fixdfdi(double);
unsigned __fixunssfsi(float);
int __ltdf2(double, double);
int __gedf2(double, double);
int __unorddf2(double, double);

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

int main(void) {
    CHECK(fegetround() == FE_TONEAREST && !fetestexcept(FE_ALL_EXCEPT));
    CHECK(jos_sqrt32(0x40c80000) == 0x40200000 &&
          jos_sqrt64(0x4002000000000000ULL) == 0x3ff8000000000000ULL);
    CHECK(!fetestexcept(FE_ALL_EXCEPT));
    CHECK(!fesetround(FE_DOWNWARD) && FLT_ROUNDS == 3);
    CHECK(!feraiseexcept(FE_DIVBYZERO) && fetestexcept(FE_ALL_EXCEPT) == FE_DIVBYZERO);
    CHECK(__adddf3(1.0, 0x1p-53) == 1.0);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == (FE_DIVBYZERO | FE_INEXACT));
    CHECK(!fesetenv(FE_DFL_ENV) && FLT_ROUNDS == 1 && !fetestexcept(FE_ALL_EXCEPT));
    CHECK(__mulsf3(1.25f, -2.0f) == -2.5f && __divdf3(1.0, 4.0) == 0.25);
    CHECK(__extendsfdf2(2.5f) == 2.5 && __truncdfsf2(-1.5) == -1.5f);
    CHECK(__floatdidf(-3) == -3.0 && __floatdidf(INT64_MIN) == -0x1p63);
    CHECK(__floatundisf(UINT64_MAX) == 0x1p64f);
    CHECK(__fixdfdi(-7.875) == -7 && __fixunssfsi(19.25f) == 19);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == FE_INEXACT);
    CHECK(fesetround(FE_UPWARD) == 0 && FLT_ROUNDS == 2);
    CHECK(__adddf3(1.0, 0x1p-53) == 1.0 + DBL_EPSILON);
    fenv_t old;
    CHECK(!feholdexcept(&old) && !fetestexcept(FE_ALL_EXCEPT));
    CHECK(!fesetround(FE_DOWNWARD) && __adddf3(1.0, 0x1p-53) == 1.0);
    CHECK(!feclearexcept(FE_ALL_EXCEPT));
    CHECK(jos_div32(0x3f800000, 0) == 0x7f800000 && fetestexcept(FE_ALL_EXCEPT) == FE_DIVBYZERO);
    CHECK(!feupdateenv(&old) && fegetround() == FE_UPWARD);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == (FE_DIVBYZERO | FE_INEXACT));
    CHECK(jos_sqrt64(0xbff0000000000000ULL) == 0x7ff8000000000000ULL && fetestexcept(FE_INVALID));
    CHECK(jos_mul32(1, 0x3f000000) == 1 && fetestexcept(FE_UNDERFLOW));
    CHECK(jos_add32(0x7f7fffff, 0x7f7fffff) == 0x7f800000 && fetestexcept(FE_OVERFLOW));
    double nan = __divdf3(0, 0);
    CHECK(__unorddf2(nan, 1) && __ltdf2(nan, 1) > 0 && __gedf2(nan, 1) < 0);
    CHECK(!__ltdf2(0, -0.0) && __gedf2(-3, -2) < 0);
    CHECK(!fesetenv(FE_DFL_ENV) && !fetestexcept(FE_ALL_EXCEPT));
    return 0;
}
