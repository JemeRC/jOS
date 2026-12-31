// File: ./jLibC/include/endian.h
// ==============================================================================
// jLibC Byte Order Conversion Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines BSD/POSIX byte-order constants and fixed-width host/big/
//              little-endian conversion helpers using compiler byte-swap built-ins.
// ==============================================================================

#ifndef JOS_JLIBC_ENDIAN_H
#define JOS_JLIBC_ENDIAN_H

#include <stdint.h>

// ==============================================================================
// 0. BYTE ORDER CONSTANTS
// ==============================================================================

#define __LITTLE_ENDIAN 1234
#define __BIG_ENDIAN    4321
#define __PDP_ENDIAN    3412
#define __BYTE_ORDER    __BYTE_ORDER__

#ifndef LITTLE_ENDIAN
#define LITTLE_ENDIAN   __LITTLE_ENDIAN
#endif
#ifndef BIG_ENDIAN
#define BIG_ENDIAN      __BIG_ENDIAN
#endif
#ifndef PDP_ENDIAN
#define PDP_ENDIAN      __PDP_ENDIAN
#endif
#ifndef BYTE_ORDER
#define BYTE_ORDER      __BYTE_ORDER
#endif


// ==============================================================================
// 1. FIXED-WIDTH CONVERSION HELPERS
// ==============================================================================

#ifdef __cplusplus
extern "C" {
#endif

#if __BYTE_ORDER == __LITTLE_ENDIAN
static inline uint16_t htobe16(uint16_t x) { return __builtin_bswap16(x); }
static inline uint16_t htole16(uint16_t x) { return x; }
static inline uint16_t be16toh(uint16_t x) { return __builtin_bswap16(x); }
static inline uint16_t le16toh(uint16_t x) { return x; }

static inline uint32_t htobe32(uint32_t x) { return __builtin_bswap32(x); }
static inline uint32_t htole32(uint32_t x) { return x; }
static inline uint32_t be32toh(uint32_t x) { return __builtin_bswap32(x); }
static inline uint32_t le32toh(uint32_t x) { return x; }

static inline uint64_t htobe64(uint64_t x) { return __builtin_bswap64(x); }
static inline uint64_t htole64(uint64_t x) { return x; }
static inline uint64_t be64toh(uint64_t x) { return __builtin_bswap64(x); }
static inline uint64_t le64toh(uint64_t x) { return x; }
#elif __BYTE_ORDER == __BIG_ENDIAN
static inline uint16_t htobe16(uint16_t x) { return x; }
static inline uint16_t htole16(uint16_t x) { return __builtin_bswap16(x); }
static inline uint16_t be16toh(uint16_t x) { return x; }
static inline uint16_t le16toh(uint16_t x) { return __builtin_bswap16(x); }

static inline uint32_t htobe32(uint32_t x) { return x; }
static inline uint32_t htole32(uint32_t x) { return __builtin_bswap32(x); }
static inline uint32_t be32toh(uint32_t x) { return x; }
static inline uint32_t le32toh(uint32_t x) { return __builtin_bswap32(x); }

static inline uint64_t htobe64(uint64_t x) { return x; }
static inline uint64_t htole64(uint64_t x) { return __builtin_bswap64(x); }
static inline uint64_t be64toh(uint64_t x) { return x; }
static inline uint64_t le64toh(uint64_t x) { return __builtin_bswap64(x); }
#else
#error "Unsupported target byte order in <endian.h>"
#endif

#ifdef __cplusplus
}
#endif

#endif