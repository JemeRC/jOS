#ifndef JOS_JLIBC_HARD_FLOAT_H
#define JOS_JLIBC_HARD_FLOAT_H

#if defined(JOS_HARD_FLOAT) && JOS_HARD_FLOAT
#ifdef __cplusplus
extern "C" {
#endif

// Raw IEEE operations for libm. Follow the active hardware rounding mode,
// set exception flags and leave errno policy to the public math functions.
float  jos_sqrtf_hw(float x);
double jos_sqrt_hw(double x);

#ifdef __cplusplus
}
#endif
#endif
#endif
