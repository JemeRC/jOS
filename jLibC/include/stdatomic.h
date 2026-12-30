// File: ./jLibC/include/stdatomic.h
// ==============================================================================
// jLibC Atomic Operations Header (ISO C11/C17)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Provides ISO C11/C17 memory orders, atomic typedefs, fences,
//              atomic_flag, and type-generic atomic operations backed by Clang
//              __c11_atomic_* (or GCC __atomic_*) built-ins.
// ==============================================================================

#ifndef JOS_JLIBC_STDATOMIC_H
#define JOS_JLIBC_STDATOMIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. LOCK-FREE FEATURE MACROS
// ==============================================================================

#if defined(__CLANG_ATOMIC_BOOL_LOCK_FREE)
    #define ATOMIC_BOOL_LOCK_FREE     __CLANG_ATOMIC_BOOL_LOCK_FREE
    #define ATOMIC_CHAR_LOCK_FREE     __CLANG_ATOMIC_CHAR_LOCK_FREE
    #define ATOMIC_CHAR16_T_LOCK_FREE __CLANG_ATOMIC_CHAR16_T_LOCK_FREE
    #define ATOMIC_CHAR32_T_LOCK_FREE __CLANG_ATOMIC_CHAR32_T_LOCK_FREE
    #define ATOMIC_WCHAR_T_LOCK_FREE  __CLANG_ATOMIC_WCHAR_T_LOCK_FREE
    #define ATOMIC_SHORT_LOCK_FREE    __CLANG_ATOMIC_SHORT_LOCK_FREE
    #define ATOMIC_INT_LOCK_FREE      __CLANG_ATOMIC_INT_LOCK_FREE
    #define ATOMIC_LONG_LOCK_FREE     __CLANG_ATOMIC_LONG_LOCK_FREE
    #define ATOMIC_LLONG_LOCK_FREE    __CLANG_ATOMIC_LLONG_LOCK_FREE
    #define ATOMIC_POINTER_LOCK_FREE  __CLANG_ATOMIC_POINTER_LOCK_FREE
#elif defined(__GCC_ATOMIC_BOOL_LOCK_FREE)
    #define ATOMIC_BOOL_LOCK_FREE     __GCC_ATOMIC_BOOL_LOCK_FREE
    #define ATOMIC_CHAR_LOCK_FREE     __GCC_ATOMIC_CHAR_LOCK_FREE
    #define ATOMIC_CHAR16_T_LOCK_FREE __GCC_ATOMIC_CHAR16_T_LOCK_FREE
    #define ATOMIC_CHAR32_T_LOCK_FREE __GCC_ATOMIC_CHAR32_T_LOCK_FREE
    #define ATOMIC_WCHAR_T_LOCK_FREE  __GCC_ATOMIC_WCHAR_T_LOCK_FREE
    #define ATOMIC_SHORT_LOCK_FREE    __GCC_ATOMIC_SHORT_LOCK_FREE
    #define ATOMIC_INT_LOCK_FREE      __GCC_ATOMIC_INT_LOCK_FREE
    #define ATOMIC_LONG_LOCK_FREE     __GCC_ATOMIC_LONG_LOCK_FREE
    #define ATOMIC_LLONG_LOCK_FREE    __GCC_ATOMIC_LLONG_LOCK_FREE
    #define ATOMIC_POINTER_LOCK_FREE  __GCC_ATOMIC_POINTER_LOCK_FREE
#endif


// ==============================================================================
// 1. MEMORY ORDERING & DEPENDENCY HELPERS
// ==============================================================================

typedef enum memory_order {
    memory_order_relaxed = __ATOMIC_RELAXED,
    memory_order_consume = __ATOMIC_CONSUME,
    memory_order_acquire = __ATOMIC_ACQUIRE,
    memory_order_release = __ATOMIC_RELEASE,
    memory_order_acq_rel = __ATOMIC_ACQ_REL,
    memory_order_seq_cst = __ATOMIC_SEQ_CST
} memory_order;

// Kept for ISO C11/C17 compatibility (deprecated in C17, removed in C23).
#define ATOMIC_VAR_INIT(value) (value)

// Carries value without extending memory_order_consume dependency chain.
#define kill_dependency(y) \
    __extension__({ __typeof__(y) __jlibc_kd = (y); __jlibc_kd; })


// ==============================================================================
// 2. STANDARD ATOMIC INTEGER & CHARACTER TYPES
// ==============================================================================

typedef _Atomic(bool)               atomic_bool;
typedef _Atomic(char)               atomic_char;
typedef _Atomic(signed char)        atomic_schar;
typedef _Atomic(unsigned char)      atomic_uchar;
typedef _Atomic(short)              atomic_short;
typedef _Atomic(unsigned short)     atomic_ushort;
typedef _Atomic(int)                atomic_int;
typedef _Atomic(unsigned int)       atomic_uint;
typedef _Atomic(long)               atomic_long;
typedef _Atomic(unsigned long)      atomic_ulong;
typedef _Atomic(long long)          atomic_llong;
typedef _Atomic(unsigned long long) atomic_ullong;

typedef _Atomic(uint_least16_t)     atomic_char16_t;
typedef _Atomic(uint_least32_t)     atomic_char32_t;
typedef _Atomic(wchar_t)            atomic_wchar_t;

typedef _Atomic(int_least8_t)       atomic_int_least8_t;
typedef _Atomic(uint_least8_t)      atomic_uint_least8_t;
typedef _Atomic(int_least16_t)      atomic_int_least16_t;
typedef _Atomic(uint_least16_t)     atomic_uint_least16_t;
typedef _Atomic(int_least32_t)      atomic_int_least32_t;
typedef _Atomic(uint_least32_t)     atomic_uint_least32_t;
typedef _Atomic(int_least64_t)      atomic_int_least64_t;
typedef _Atomic(uint_least64_t)     atomic_uint_least64_t;

typedef _Atomic(int_fast8_t)        atomic_int_fast8_t;
typedef _Atomic(uint_fast8_t)       atomic_uint_fast8_t;
typedef _Atomic(int_fast16_t)       atomic_int_fast16_t;
typedef _Atomic(uint_fast16_t)      atomic_uint_fast16_t;
typedef _Atomic(int_fast32_t)       atomic_int_fast32_t;
typedef _Atomic(uint_fast32_t)      atomic_uint_fast32_t;
typedef _Atomic(int_fast64_t)       atomic_int_fast64_t;
typedef _Atomic(uint_fast64_t)      atomic_uint_fast64_t;

typedef _Atomic(intptr_t)           atomic_intptr_t;
typedef _Atomic(uintptr_t)          atomic_uintptr_t;
typedef _Atomic(size_t)             atomic_size_t;
typedef _Atomic(ptrdiff_t)          atomic_ptrdiff_t;
typedef _Atomic(intmax_t)           atomic_intmax_t;
typedef _Atomic(uintmax_t)          atomic_uintmax_t;


// ==============================================================================
// 3. FENCES & ATOMIC FLAG
// ==============================================================================

#define ATOMIC_FLAG_INIT { 0 }

#if defined(__clang__)

typedef struct atomic_flag {
    _Atomic(bool) _Value;
} atomic_flag;

static inline void atomic_thread_fence(memory_order order) {
    __c11_atomic_thread_fence(order);
}

static inline void atomic_signal_fence(memory_order order) {
    __c11_atomic_signal_fence(order);
}

static inline bool atomic_flag_test_and_set_explicit(volatile atomic_flag* obj,
                                                     memory_order order) {
    return __c11_atomic_exchange(&obj->_Value, true, order);
}

static inline void atomic_flag_clear_explicit(volatile atomic_flag* obj,
                                              memory_order order) {
    __c11_atomic_store(&obj->_Value, false, order);
}

#else

typedef struct atomic_flag {
    unsigned char _Value;
} atomic_flag;

static inline void atomic_thread_fence(memory_order order) {
    __atomic_thread_fence(order);
}

static inline void atomic_signal_fence(memory_order order) {
    __atomic_signal_fence(order);
}

static inline bool atomic_flag_test_and_set_explicit(volatile atomic_flag* obj,
                                                     memory_order order) {
    return __atomic_test_and_set(&obj->_Value, order);
}

static inline void atomic_flag_clear_explicit(volatile atomic_flag* obj,
                                              memory_order order) {
    __atomic_clear(&obj->_Value, order);
}

#endif

static inline bool atomic_flag_test_and_set(volatile atomic_flag* obj) {
    return atomic_flag_test_and_set_explicit(obj, memory_order_seq_cst);
}

static inline void atomic_flag_clear(volatile atomic_flag* obj) {
    atomic_flag_clear_explicit(obj, memory_order_seq_cst);
}


// ==============================================================================
// 4. GENERIC ATOMIC OPERATIONS
// ==============================================================================

#if defined(__clang__)

#define atomic_init(obj, desired) \
    __c11_atomic_init((obj), (desired))

#define atomic_is_lock_free(obj) \
    __c11_atomic_is_lock_free(sizeof(*(obj)))

#define atomic_store_explicit(obj, desired, order) \
    __c11_atomic_store((obj), (desired), (order))

#define atomic_load_explicit(obj, order) \
    __c11_atomic_load((obj), (order))

#define atomic_exchange_explicit(obj, desired, order) \
    __c11_atomic_exchange((obj), (desired), (order))

#define atomic_compare_exchange_strong_explicit(obj, expected, desired, succ, fail) \
    __c11_atomic_compare_exchange_strong((obj), (expected), (desired), (succ), (fail))

#define atomic_compare_exchange_weak_explicit(obj, expected, desired, succ, fail) \
    __c11_atomic_compare_exchange_weak((obj), (expected), (desired), (succ), (fail))

#define atomic_fetch_add_explicit(obj, operand, order) \
    __c11_atomic_fetch_add((obj), (operand), (order))

#define atomic_fetch_sub_explicit(obj, operand, order) \
    __c11_atomic_fetch_sub((obj), (operand), (order))

#define atomic_fetch_or_explicit(obj, operand, order) \
    __c11_atomic_fetch_or((obj), (operand), (order))

#define atomic_fetch_xor_explicit(obj, operand, order) \
    __c11_atomic_fetch_xor((obj), (operand), (order))

#define atomic_fetch_and_explicit(obj, operand, order) \
    __c11_atomic_fetch_and((obj), (operand), (order))

#else

#define atomic_init(obj, desired) \
    (*(obj) = (desired))

#define atomic_is_lock_free(obj) \
    __atomic_is_lock_free(sizeof(*(obj)), (obj))

#define atomic_store_explicit(obj, desired, order)                               \
    __extension__({                                                              \
        __typeof__(obj) __jlibc_ptr = (obj);                                     \
        __typeof__(*__jlibc_ptr) __jlibc_val = (desired);                        \
        __atomic_store(__jlibc_ptr, &__jlibc_val, (order));                      \
    })

#define atomic_load_explicit(obj, order)                                         \
    __extension__({                                                              \
        __typeof__(obj) __jlibc_ptr = (obj);                                     \
        __typeof__(*__jlibc_ptr) __jlibc_ret;                                    \
        __atomic_load(__jlibc_ptr, &__jlibc_ret, (order));                       \
        __jlibc_ret;                                                             \
    })

#define atomic_exchange_explicit(obj, desired, order)                            \
    __extension__({                                                              \
        __typeof__(obj) __jlibc_ptr = (obj);                                     \
        __typeof__(*__jlibc_ptr) __jlibc_val = (desired);                        \
        __typeof__(*__jlibc_ptr) __jlibc_ret;                                    \
        __atomic_exchange(__jlibc_ptr, &__jlibc_val, &__jlibc_ret, (order));     \
        __jlibc_ret;                                                             \
    })

#define atomic_compare_exchange_strong_explicit(obj, expected, desired, succ, fail) \
    __extension__({                                                              \
        __typeof__(obj) __jlibc_ptr = (obj);                                     \
        __typeof__(*__jlibc_ptr) __jlibc_des = (desired);                        \
        __atomic_compare_exchange(__jlibc_ptr, (expected), &__jlibc_des,         \
                                  false, (succ), (fail));                        \
    })

#define atomic_compare_exchange_weak_explicit(obj, expected, desired, succ, fail) \
    __extension__({                                                              \
        __typeof__(obj) __jlibc_ptr = (obj);                                     \
        __typeof__(*__jlibc_ptr) __jlibc_des = (desired);                        \
        __atomic_compare_exchange(__jlibc_ptr, (expected), &__jlibc_des,         \
                                  true, (succ), (fail));                         \
    })

// GCC's __atomic builtins count bytes for pointers. Scale only the pointer
// case and keep both arguments single-evaluation, even for side effects.
#define _JLIBC_ATOMIC_DELTA(obj, operand)                                    \
    __builtin_choose_expr(__builtin_classify_type(*(obj)) == 5,             \
        (size_t)(operand) * sizeof(*__builtin_choose_expr(                  \
            __builtin_classify_type(*(obj)) == 5, *(obj), (char*)0)),       \
        (operand))

#define atomic_fetch_add_explicit(obj, operand, order) \
    __atomic_fetch_add((obj), _JLIBC_ATOMIC_DELTA(obj, operand), (order))

#define atomic_fetch_sub_explicit(obj, operand, order) \
    __atomic_fetch_sub((obj), _JLIBC_ATOMIC_DELTA(obj, operand), (order))

#define atomic_fetch_or_explicit(obj, operand, order) \
    __atomic_fetch_or((obj), (operand), (order))

#define atomic_fetch_xor_explicit(obj, operand, order) \
    __atomic_fetch_xor((obj), (operand), (order))

#define atomic_fetch_and_explicit(obj, operand, order) \
    __atomic_fetch_and((obj), (operand), (order))

#endif

// Default sequentially-consistent convenience wrappers.
#define atomic_store(obj, desired) \
    atomic_store_explicit((obj), (desired), memory_order_seq_cst)

#define atomic_load(obj) \
    atomic_load_explicit((obj), memory_order_seq_cst)

#define atomic_exchange(obj, desired) \
    atomic_exchange_explicit((obj), (desired), memory_order_seq_cst)

#define atomic_compare_exchange_strong(obj, expected, desired) \
    atomic_compare_exchange_strong_explicit((obj), (expected), (desired), \
                                            memory_order_seq_cst, memory_order_seq_cst)

#define atomic_compare_exchange_weak(obj, expected, desired) \
    atomic_compare_exchange_weak_explicit((obj), (expected), (desired), \
                                          memory_order_seq_cst, memory_order_seq_cst)

#define atomic_fetch_add(obj, operand) \
    atomic_fetch_add_explicit((obj), (operand), memory_order_seq_cst)

#define atomic_fetch_sub(obj, operand) \
    atomic_fetch_sub_explicit((obj), (operand), memory_order_seq_cst)

#define atomic_fetch_or(obj, operand) \
    atomic_fetch_or_explicit((obj), (operand), memory_order_seq_cst)

#define atomic_fetch_xor(obj, operand) \
    atomic_fetch_xor_explicit((obj), (operand), memory_order_seq_cst)

#define atomic_fetch_and(obj, operand) \
    atomic_fetch_and_explicit((obj), (operand), memory_order_seq_cst)

#ifdef __cplusplus
}
#endif

#endif
