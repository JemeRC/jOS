// File: ./jLibC/include/search.h
// ==============================================================================
// jLibC Search Tables Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares POSIX linear search, binary search tree, hash table,
//              and doubly-linked queue helpers.
// ==============================================================================

#ifndef JOS_JLIBC_SEARCH_H
#define JOS_JLIBC_SEARCH_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
    #define _JLIBC_RESTRICT
#else
    #define _JLIBC_RESTRICT restrict
#endif

// ==============================================================================
// 0. TYPES & ENUMS
// ==============================================================================

typedef struct entry {
    char* key;
    void* data;
} ENTRY;

typedef enum {
    FIND  = 0,
    ENTER = 1
} ACTION;

typedef enum {
    preorder  = 0,
    postorder = 1,
    endorder  = 2,
    leaf      = 3
} VISIT;

struct qelem {
    struct qelem* q_forw;
    struct qelem* q_back;
    char          q_data[1];
};


// ==============================================================================
// 1. LINEAR SEARCH
// ==============================================================================

void* lfind(const void* key,
            const void* base,
            size_t* nelp,
            size_t width,
            int (*compar)(const void*, const void*));

void* lsearch(const void* key,
              void* base,
              size_t* nelp,
              size_t width,
              int (*compar)(const void*, const void*));


// ==============================================================================
// 2. BINARY SEARCH TREE (AVL)
// ==============================================================================

void* tsearch(const void* key,
              void** rootp,
              int (*compar)(const void*, const void*));

void* tfind(const void* key,
            void* const* rootp,
            int (*compar)(const void*, const void*));

void* tdelete(const void* _JLIBC_RESTRICT key,
              void** _JLIBC_RESTRICT rootp,
              int (*compar)(const void*, const void*));

void twalk(const void* root,
           void (*action)(const void* nodep, VISIT value, int level));

// Extension: frees all nodes in root, invoking free_node(key) if non-NULL.
void tdestroy(void* root, void (*free_node)(void* nodep));


// ==============================================================================
// 3. HASH TABLE
// ==============================================================================

int hcreate(size_t nel);
ENTRY* hsearch(ENTRY item, ACTION action);
void hdestroy(void);


// ==============================================================================
// 4. QUEUE OPERATIONS
// ==============================================================================

void insque(void* elem, void* prev);
void remque(void* elem);

#undef _JLIBC_RESTRICT

#ifdef __cplusplus
}
#endif

#endif