#ifndef JOS_SOFT_FLOAT_H
#define JOS_SOFT_FLOAT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// IEEE binary32 and binary64 bit patterns. No FP registers are needed.
uint32_t jos_add32(uint32_t a, uint32_t b);
uint32_t jos_sub32(uint32_t a, uint32_t b);
uint32_t jos_mul32(uint32_t a, uint32_t b);
uint32_t jos_div32(uint32_t a, uint32_t b);
uint32_t jos_sqrt32(uint32_t a);
uint64_t jos_add64(uint64_t a, uint64_t b);
uint64_t jos_sub64(uint64_t a, uint64_t b);
uint64_t jos_mul64(uint64_t a, uint64_t b);
uint64_t jos_div64(uint64_t a, uint64_t b);
uint64_t jos_sqrt64(uint64_t a);

#ifdef __cplusplus
}
#endif
#endif
