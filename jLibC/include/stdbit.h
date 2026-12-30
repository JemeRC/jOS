// File: ./jLibC/include/stdbit.h
// ==============================================================================
// jLibC Bit and Byte Utilities Header (ISO C23)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines endianness macros and inline/type-generic bit utilities
//              (leading/trailing counts, popcount, single-bit test, bit width,
//              bit floor/ceil) backed by GCC/Clang built-ins.
// ==============================================================================

#ifndef JOS_JLIBC_STDBIT_H
#define JOS_JLIBC_STDBIT_H

#include <stdbool.h>

// ==============================================================================
// 0. VERSION & ENDIANNESS MACROS
// ==============================================================================

#define __STDC_VERSION_STDBIT_H__ 202311L

#define __STDC_ENDIAN_LITTLE__    __ORDER_LITTLE_ENDIAN__
#define __STDC_ENDIAN_BIG__       __ORDER_BIG_ENDIAN__
#define __STDC_ENDIAN_NATIVE__    __BYTE_ORDER__

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 1. INTERNAL WIDTH HELPERS
// ==============================================================================

#define _JLIBC_BIT_WIDTH_OF(type) ((unsigned int)(sizeof(type) * __CHAR_BIT__))


// ==============================================================================
// 2. COUNT LEADING ZEROS & ONES
// ==============================================================================

static inline unsigned int stdc_leading_zeros_uc(unsigned char value) {
    if (value == 0U) return _JLIBC_BIT_WIDTH_OF(unsigned char);
    unsigned int pad = _JLIBC_BIT_WIDTH_OF(unsigned int) -
                       _JLIBC_BIT_WIDTH_OF(unsigned char);
    return (unsigned int)__builtin_clz((unsigned int)value) - pad;
}

static inline unsigned int stdc_leading_zeros_us(unsigned short value) {
    if (value == 0U) return _JLIBC_BIT_WIDTH_OF(unsigned short);
    unsigned int pad = _JLIBC_BIT_WIDTH_OF(unsigned int) -
                       _JLIBC_BIT_WIDTH_OF(unsigned short);
    return (unsigned int)__builtin_clz((unsigned int)value) - pad;
}

static inline unsigned int stdc_leading_zeros_ui(unsigned int value) {
    return (value == 0U) ? _JLIBC_BIT_WIDTH_OF(unsigned int)
                         : (unsigned int)__builtin_clz(value);
}

static inline unsigned int stdc_leading_zeros_ul(unsigned long value) {
    return (value == 0UL) ? _JLIBC_BIT_WIDTH_OF(unsigned long)
                          : (unsigned int)__builtin_clzl(value);
}

static inline unsigned int stdc_leading_zeros_ull(unsigned long long value) {
    return (value == 0ULL) ? _JLIBC_BIT_WIDTH_OF(unsigned long long)
                           : (unsigned int)__builtin_clzll(value);
}

static inline unsigned int stdc_leading_ones_uc(unsigned char value) {
    return stdc_leading_zeros_uc((unsigned char)~value);
}

static inline unsigned int stdc_leading_ones_us(unsigned short value) {
    return stdc_leading_zeros_us((unsigned short)~value);
}

static inline unsigned int stdc_leading_ones_ui(unsigned int value) {
    return stdc_leading_zeros_ui(~value);
}

static inline unsigned int stdc_leading_ones_ul(unsigned long value) {
    return stdc_leading_zeros_ul(~value);
}

static inline unsigned int stdc_leading_ones_ull(unsigned long long value) {
    return stdc_leading_zeros_ull(~value);
}


// ==============================================================================
// 3. COUNT TRAILING ZEROS & ONES
// ==============================================================================

static inline unsigned int stdc_trailing_zeros_uc(unsigned char value) {
    return (value == 0U) ? _JLIBC_BIT_WIDTH_OF(unsigned char)
                         : (unsigned int)__builtin_ctz((unsigned int)value);
}

static inline unsigned int stdc_trailing_zeros_us(unsigned short value) {
    return (value == 0U) ? _JLIBC_BIT_WIDTH_OF(unsigned short)
                         : (unsigned int)__builtin_ctz((unsigned int)value);
}

static inline unsigned int stdc_trailing_zeros_ui(unsigned int value) {
    return (value == 0U) ? _JLIBC_BIT_WIDTH_OF(unsigned int)
                         : (unsigned int)__builtin_ctz(value);
}

static inline unsigned int stdc_trailing_zeros_ul(unsigned long value) {
    return (value == 0UL) ? _JLIBC_BIT_WIDTH_OF(unsigned long)
                          : (unsigned int)__builtin_ctzl(value);
}

static inline unsigned int stdc_trailing_zeros_ull(unsigned long long value) {
    return (value == 0ULL) ? _JLIBC_BIT_WIDTH_OF(unsigned long long)
                           : (unsigned int)__builtin_ctzll(value);
}

static inline unsigned int stdc_trailing_ones_uc(unsigned char value) {
    return stdc_trailing_zeros_uc((unsigned char)~value);
}

static inline unsigned int stdc_trailing_ones_us(unsigned short value) {
    return stdc_trailing_zeros_us((unsigned short)~value);
}

static inline unsigned int stdc_trailing_ones_ui(unsigned int value) {
    return stdc_trailing_zeros_ui(~value);
}

static inline unsigned int stdc_trailing_ones_ul(unsigned long value) {
    return stdc_trailing_zeros_ul(~value);
}

static inline unsigned int stdc_trailing_ones_ull(unsigned long long value) {
    return stdc_trailing_zeros_ull(~value);
}


// ==============================================================================
// 4. FIRST LEADING / TRAILING ZERO & ONE (1-BASED, 0 IF NONE)
// ==============================================================================

static inline unsigned int stdc_first_leading_zero_uc(unsigned char value) {
    unsigned int n = stdc_leading_ones_uc(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned char)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_leading_zero_us(unsigned short value) {
    unsigned int n = stdc_leading_ones_us(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned short)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_leading_zero_ui(unsigned int value) {
    unsigned int n = stdc_leading_ones_ui(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned int)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_leading_zero_ul(unsigned long value) {
    unsigned int n = stdc_leading_ones_ul(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned long)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_leading_zero_ull(unsigned long long value) {
    unsigned int n = stdc_leading_ones_ull(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned long long)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_leading_one_uc(unsigned char value) {
    return (value == 0U) ? 0U : (stdc_leading_zeros_uc(value) + 1U);
}

static inline unsigned int stdc_first_leading_one_us(unsigned short value) {
    return (value == 0U) ? 0U : (stdc_leading_zeros_us(value) + 1U);
}

static inline unsigned int stdc_first_leading_one_ui(unsigned int value) {
    return (value == 0U) ? 0U : (stdc_leading_zeros_ui(value) + 1U);
}

static inline unsigned int stdc_first_leading_one_ul(unsigned long value) {
    return (value == 0UL) ? 0U : (stdc_leading_zeros_ul(value) + 1U);
}

static inline unsigned int stdc_first_leading_one_ull(unsigned long long value) {
    return (value == 0ULL) ? 0U : (stdc_leading_zeros_ull(value) + 1U);
}

static inline unsigned int stdc_first_trailing_zero_uc(unsigned char value) {
    unsigned int n = stdc_trailing_ones_uc(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned char)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_trailing_zero_us(unsigned short value) {
    unsigned int n = stdc_trailing_ones_us(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned short)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_trailing_zero_ui(unsigned int value) {
    unsigned int n = stdc_trailing_ones_ui(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned int)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_trailing_zero_ul(unsigned long value) {
    unsigned int n = stdc_trailing_ones_ul(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned long)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_trailing_zero_ull(unsigned long long value) {
    unsigned int n = stdc_trailing_ones_ull(value);
    return (n == _JLIBC_BIT_WIDTH_OF(unsigned long long)) ? 0U : (n + 1U);
}

static inline unsigned int stdc_first_trailing_one_uc(unsigned char value) {
    return (value == 0U) ? 0U : (stdc_trailing_zeros_uc(value) + 1U);
}

static inline unsigned int stdc_first_trailing_one_us(unsigned short value) {
    return (value == 0U) ? 0U : (stdc_trailing_zeros_us(value) + 1U);
}

static inline unsigned int stdc_first_trailing_one_ui(unsigned int value) {
    return (value == 0U) ? 0U : (stdc_trailing_zeros_ui(value) + 1U);
}

static inline unsigned int stdc_first_trailing_one_ul(unsigned long value) {
    return (value == 0UL) ? 0U : (stdc_trailing_zeros_ul(value) + 1U);
}

static inline unsigned int stdc_first_trailing_one_ull(unsigned long long value) {
    return (value == 0ULL) ? 0U : (stdc_trailing_zeros_ull(value) + 1U);
}


// ==============================================================================
// 5. POPULATION COUNT & SINGLE-BIT TEST
// ==============================================================================

static inline unsigned int stdc_count_ones_uc(unsigned char value) {
    return (unsigned int)__builtin_popcount((unsigned int)value);
}

static inline unsigned int stdc_count_ones_us(unsigned short value) {
    return (unsigned int)__builtin_popcount((unsigned int)value);
}

static inline unsigned int stdc_count_ones_ui(unsigned int value) {
    return (unsigned int)__builtin_popcount(value);
}

static inline unsigned int stdc_count_ones_ul(unsigned long value) {
    return (unsigned int)__builtin_popcountl(value);
}

static inline unsigned int stdc_count_ones_ull(unsigned long long value) {
    return (unsigned int)__builtin_popcountll(value);
}

static inline unsigned int stdc_count_zeros_uc(unsigned char value) {
    return _JLIBC_BIT_WIDTH_OF(unsigned char) - stdc_count_ones_uc(value);
}

static inline unsigned int stdc_count_zeros_us(unsigned short value) {
    return _JLIBC_BIT_WIDTH_OF(unsigned short) - stdc_count_ones_us(value);
}

static inline unsigned int stdc_count_zeros_ui(unsigned int value) {
    return _JLIBC_BIT_WIDTH_OF(unsigned int) - stdc_count_ones_ui(value);
}

static inline unsigned int stdc_count_zeros_ul(unsigned long value) {
    return _JLIBC_BIT_WIDTH_OF(unsigned long) - stdc_count_ones_ul(value);
}

static inline unsigned int stdc_count_zeros_ull(unsigned long long value) {
    return _JLIBC_BIT_WIDTH_OF(unsigned long long) - stdc_count_ones_ull(value);
}

static inline bool stdc_has_single_bit_uc(unsigned char value) {
    return (value != 0U) && (((unsigned int)value & ((unsigned int)value - 1U)) == 0U);
}

static inline bool stdc_has_single_bit_us(unsigned short value) {
    return (value != 0U) && (((unsigned int)value & ((unsigned int)value - 1U)) == 0U);
}

static inline bool stdc_has_single_bit_ui(unsigned int value) {
    return (value != 0U) && ((value & (value - 1U)) == 0U);
}

static inline bool stdc_has_single_bit_ul(unsigned long value) {
    return (value != 0UL) && ((value & (value - 1UL)) == 0UL);
}

static inline bool stdc_has_single_bit_ull(unsigned long long value) {
    return (value != 0ULL) && ((value & (value - 1ULL)) == 0ULL);
}


// ==============================================================================
// 6. BIT WIDTH, FLOOR & CEILING
// ==============================================================================

static inline unsigned int stdc_bit_width_uc(unsigned char value) {
    return (value == 0U) ? 0U
                         : (_JLIBC_BIT_WIDTH_OF(unsigned char) -
                            stdc_leading_zeros_uc(value));
}

static inline unsigned int stdc_bit_width_us(unsigned short value) {
    return (value == 0U) ? 0U
                         : (_JLIBC_BIT_WIDTH_OF(unsigned short) -
                            stdc_leading_zeros_us(value));
}

static inline unsigned int stdc_bit_width_ui(unsigned int value) {
    return (value == 0U) ? 0U
                         : (_JLIBC_BIT_WIDTH_OF(unsigned int) -
                            stdc_leading_zeros_ui(value));
}

static inline unsigned int stdc_bit_width_ul(unsigned long value) {
    return (value == 0UL) ? 0U
                          : (_JLIBC_BIT_WIDTH_OF(unsigned long) -
                             stdc_leading_zeros_ul(value));
}

static inline unsigned int stdc_bit_width_ull(unsigned long long value) {
    return (value == 0ULL) ? 0U
                           : (_JLIBC_BIT_WIDTH_OF(unsigned long long) -
                              stdc_leading_zeros_ull(value));
}

static inline unsigned char stdc_bit_floor_uc(unsigned char value) {
    if (value == 0U) return 0U;
    return (unsigned char)(1U << (stdc_bit_width_uc(value) - 1U));
}

static inline unsigned short stdc_bit_floor_us(unsigned short value) {
    if (value == 0U) return 0U;
    return (unsigned short)(1U << (stdc_bit_width_us(value) - 1U));
}

static inline unsigned int stdc_bit_floor_ui(unsigned int value) {
    if (value == 0U) return 0U;
    return 1U << (stdc_bit_width_ui(value) - 1U);
}

static inline unsigned long stdc_bit_floor_ul(unsigned long value) {
    if (value == 0UL) return 0UL;
    return 1UL << (stdc_bit_width_ul(value) - 1U);
}

static inline unsigned long long stdc_bit_floor_ull(unsigned long long value) {
    if (value == 0ULL) return 0ULL;
    return 1ULL << (stdc_bit_width_ull(value) - 1U);
}

static inline unsigned char stdc_bit_ceil_uc(unsigned char value) {
    if (value <= 1U) return 1U;
    unsigned int w = stdc_bit_width_uc((unsigned char)(value - 1U));
    return (w >= _JLIBC_BIT_WIDTH_OF(unsigned char)) ? 0U : (unsigned char)(1U << w);
}

static inline unsigned short stdc_bit_ceil_us(unsigned short value) {
    if (value <= 1U) return 1U;
    unsigned int w = stdc_bit_width_us((unsigned short)(value - 1U));
    return (w >= _JLIBC_BIT_WIDTH_OF(unsigned short)) ? 0U : (unsigned short)(1U << w);
}

static inline unsigned int stdc_bit_ceil_ui(unsigned int value) {
    if (value <= 1U) return 1U;
    unsigned int w = stdc_bit_width_ui(value - 1U);
    return (w >= _JLIBC_BIT_WIDTH_OF(unsigned int)) ? 0U : (1U << w);
}

static inline unsigned long stdc_bit_ceil_ul(unsigned long value) {
    if (value <= 1UL) return 1UL;
    unsigned int w = stdc_bit_width_ul(value - 1UL);
    return (w >= _JLIBC_BIT_WIDTH_OF(unsigned long)) ? 0UL : (1UL << w);
}

static inline unsigned long long stdc_bit_ceil_ull(unsigned long long value) {
    if (value <= 1ULL) return 1ULL;
    unsigned int w = stdc_bit_width_ull(value - 1ULL);
    return (w >= _JLIBC_BIT_WIDTH_OF(unsigned long long)) ? 0ULL : (1ULL << w);
}

#ifdef __cplusplus
}
#endif


// ==============================================================================
// 7. TYPE-GENERIC MACROS (ISO C11 _Generic)
// ==============================================================================

#ifndef __cplusplus
#define _JLIBC_STDBIT_GENERIC(prefix, value)           \
    _Generic((value),                                  \
        unsigned char:      prefix##_uc,               \
        unsigned short:     prefix##_us,               \
        unsigned int:       prefix##_ui,               \
        unsigned long:      prefix##_ul,               \
        unsigned long long: prefix##_ull)(value)

#define stdc_leading_zeros(value)       _JLIBC_STDBIT_GENERIC(stdc_leading_zeros, value)
#define stdc_leading_ones(value)        _JLIBC_STDBIT_GENERIC(stdc_leading_ones, value)
#define stdc_trailing_zeros(value)      _JLIBC_STDBIT_GENERIC(stdc_trailing_zeros, value)
#define stdc_trailing_ones(value)       _JLIBC_STDBIT_GENERIC(stdc_trailing_ones, value)
#define stdc_first_leading_zero(value)  _JLIBC_STDBIT_GENERIC(stdc_first_leading_zero, value)
#define stdc_first_leading_one(value)   _JLIBC_STDBIT_GENERIC(stdc_first_leading_one, value)
#define stdc_first_trailing_zero(value) _JLIBC_STDBIT_GENERIC(stdc_first_trailing_zero, value)
#define stdc_first_trailing_one(value)  _JLIBC_STDBIT_GENERIC(stdc_first_trailing_one, value)
#define stdc_count_zeros(value)         _JLIBC_STDBIT_GENERIC(stdc_count_zeros, value)
#define stdc_count_ones(value)          _JLIBC_STDBIT_GENERIC(stdc_count_ones, value)
#define stdc_has_single_bit(value)      _JLIBC_STDBIT_GENERIC(stdc_has_single_bit, value)
#define stdc_bit_width(value)           _JLIBC_STDBIT_GENERIC(stdc_bit_width, value)
#define stdc_bit_floor(value)           _JLIBC_STDBIT_GENERIC(stdc_bit_floor, value)
#define stdc_bit_ceil(value)            _JLIBC_STDBIT_GENERIC(stdc_bit_ceil, value)
#endif

#endif