// File: ./jLibC/src/search/search.c
// ==============================================================================
// jLibC Search Tables Implementation
// ==============================================================================

#include <search.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// ==============================================================================
// 0. LINEAR SEARCH
// ==============================================================================

void* lfind(const void* key,
            const void* base,
            size_t* nelp,
            size_t width,
            int (*compar)(const void*, const void*)) {
    if (key == NULL || base == NULL || nelp == NULL || compar == NULL) {
        return NULL;
    }
    const unsigned char* cur = (const unsigned char*)base;
    size_t n = *nelp;
    for (size_t i = 0U; i < n; i++) {
        if (compar(key, cur) == 0) {
            return (void*)cur;
        }
        cur += width;
    }
    return NULL;
}

void* lsearch(const void* key,
              void* base,
              size_t* nelp,
              size_t width,
              int (*compar)(const void*, const void*)) {
    if (key == NULL || base == NULL || nelp == NULL || compar == NULL) {
        return NULL;
    }
    void* found = lfind(key, base, nelp, width, compar);
    if (found != NULL) {
        return found;
    }
    unsigned char* dst = (unsigned char*)base + (*nelp) * width;
    if (width > 0U) {
        memcpy(dst, key, width);
    }
    (*nelp)++;
    return (void*)dst;
}


// ==============================================================================
// 1. BINARY SEARCH TREE (AVL)
// ==============================================================================

// key must remain the first field so callers may read *(const void**)nodep.
typedef struct tnode {
    const void*   key;
    struct tnode* left;
    struct tnode* right;
    int           height;
} tnode_t;

// AVL height is <= 1.44 * log2(N), so 128 exceeds any 64-bit address space.
#define TSEARCH_MAX_DEPTH 128U

static inline int node_height(const tnode_t* n) {
    return (n != NULL) ? n->height : 0;
}

static void update_height(tnode_t* n) {
    int lh = node_height(n->left);
    int rh = node_height(n->right);
    n->height = ((lh > rh) ? lh : rh) + 1;
}

static tnode_t* rotate_left(tnode_t* x) {
    tnode_t* y = x->right;
    x->right = y->left;
    y->left = x;
    update_height(x);
    update_height(y);
    return y;
}

static tnode_t* rotate_right(tnode_t* y) {
    tnode_t* x = y->left;
    y->left = x->right;
    x->right = y;
    update_height(y);
    update_height(x);
    return x;
}

static tnode_t* rebalance(tnode_t* n) {
    update_height(n);
    int bal = node_height(n->left) - node_height(n->right);
    if (bal > 1) {
        if (node_height(n->left->left) < node_height(n->left->right)) {
            n->left = rotate_left(n->left);
        }
        return rotate_right(n);
    }
    if (bal < -1) {
        if (node_height(n->right->right) < node_height(n->right->left)) {
            n->right = rotate_right(n->right);
        }
        return rotate_left(n);
    }
    return n;
}

void* tfind(const void* key,
            void* const* rootp,
            int (*compar)(const void*, const void*)) {
    if (rootp == NULL || compar == NULL) {
        return NULL;
    }
    const tnode_t* cur = (const tnode_t*)*rootp;
    while (cur != NULL) {
        int cmp = compar(key, cur->key);
        if (cmp == 0) {
            return (void*)cur;
        }
        cur = (cmp < 0) ? cur->left : cur->right;
    }
    return NULL;
}

void* tsearch(const void* key,
              void** rootp,
              int (*compar)(const void*, const void*)) {
    if (rootp == NULL || compar == NULL) {
        return NULL;
    }

    tnode_t** path[TSEARCH_MAX_DEPTH];
    size_t depth = 0U;
    tnode_t** cur = (tnode_t**)rootp;
    path[0] = cur;

    while (*cur != NULL) {
        int cmp = compar(key, (*cur)->key);
        if (cmp == 0) {
            return (void*)*cur;
        }
        if (depth + 1U >= TSEARCH_MAX_DEPTH) {
            errno = ENOMEM;
            return NULL;
        }
        cur = (cmp < 0) ? &(*cur)->left : &(*cur)->right;
        path[++depth] = cur;
    }

    tnode_t* node = (tnode_t*)malloc(sizeof(*node));
    if (node == NULL) {
        return NULL;
    }
    node->key    = key;
    node->left   = NULL;
    node->right  = NULL;
    node->height = 1;
    *cur = node;

    for (size_t i = depth; i > 0U; i--) {
        *path[i - 1U] = rebalance(*path[i - 1U]);
    }
    return (void*)node;
}

void* tdelete(const void* restrict key,
              void** restrict rootp,
              int (*compar)(const void*, const void*)) {
    if (rootp == NULL || *rootp == NULL || compar == NULL) {
        return NULL;
    }

    tnode_t** path[TSEARCH_MAX_DEPTH];
    size_t depth = 0U;
    tnode_t** cur = (tnode_t**)rootp;
    path[0] = cur;

    while (*cur != NULL) {
        int cmp = compar(key, (*cur)->key);
        if (cmp == 0) {
            break;
        }
        if (depth + 1U >= TSEARCH_MAX_DEPTH) {
            return NULL;
        }
        cur = (cmp < 0) ? &(*cur)->left : &(*cur)->right;
        path[++depth] = cur;
    }

    tnode_t* target = *cur;
    if (target == NULL) {
        return NULL;
    }

    size_t target_idx = depth;
    tnode_t* parent = (target_idx > 0U) ? *path[target_idx - 1U] : NULL;

    if (target->left == NULL || target->right == NULL) {
        tnode_t* child = (target->left != NULL) ? target->left : target->right;
        *path[target_idx] = child;
        free(target);
        for (size_t i = target_idx; i > 0U; i--) {
            *path[i - 1U] = rebalance(*path[i - 1U]);
        }
    } else {
        if (depth + 1U >= TSEARCH_MAX_DEPTH) {
            return NULL;
        }
        tnode_t** s_slot = &target->right;
        path[++depth] = s_slot;
        while ((*s_slot)->left != NULL) {
            if (depth + 1U >= TSEARCH_MAX_DEPTH) {
                return NULL;
            }
            s_slot = &(*s_slot)->left;
            path[++depth] = s_slot;
        }

        size_t succ_idx = depth;
        tnode_t* succ = *s_slot;
        size_t rebal_start;

        if (succ_idx == target_idx + 1U) {
            succ->left = target->left;
            *path[target_idx] = succ;
            rebal_start = target_idx;
        } else {
            *path[succ_idx] = succ->right;
            succ->left  = target->left;
            succ->right = target->right;
            *path[target_idx] = succ;
            // path[target_idx + 1U] used to point into freed target->right.
            path[target_idx + 1U] = &succ->right;
            rebal_start = succ_idx - 1U;
        }

        free(target);
        for (size_t i = rebal_start + 1U; i > 0U; i--) {
            *path[i - 1U] = rebalance(*path[i - 1U]);
        }
    }

    if (parent != NULL) {
        return (void*)parent;
    }
    return (*rootp != NULL) ? *rootp : (void*)rootp;
}

static void twalk_node(const tnode_t* node,
                       void (*action)(const void*, VISIT, int),
                       int level) {
    if (node == NULL) {
        return;
    }
    if (node->left == NULL && node->right == NULL) {
        action(node, leaf, level);
        return;
    }
    action(node, preorder, level);
    if (node->left != NULL) {
        twalk_node(node->left, action, level + 1);
    }
    action(node, postorder, level);
    if (node->right != NULL) {
        twalk_node(node->right, action, level + 1);
    }
    action(node, endorder, level);
}

void twalk(const void* root,
           void (*action)(const void* nodep, VISIT value, int level)) {
    if (root == NULL || action == NULL) {
        return;
    }
    twalk_node((const tnode_t*)root, action, 0);
}

void tdestroy(void* root, void (*free_node)(void* nodep)) {
    if (root == NULL) {
        return;
    }
    tnode_t* node = (tnode_t*)root;
    tdestroy(node->left, free_node);
    tdestroy(node->right, free_node);
    if (free_node != NULL) {
        free_node((void*)node->key);
    }
    free(node);
}


// ==============================================================================
// 2. HASH TABLE (OPEN ADDRESSING, FNV-1a 64-BIT)
// ==============================================================================

typedef struct {
    ENTRY         entry;
    unsigned char used;
} htable_slot_t;

typedef struct {
    htable_slot_t* slots;
    size_t         cap;
    size_t         count;
    size_t         max_items;
} htable_t;

static htable_t g_htable;

static uint64_t hash_key(const char* s) {
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char* p = (const unsigned char*)s; *p != '\0'; p++) {
        h ^= (uint64_t)*p;
        h *= 1099511628211ULL;
    }
    return h;
}

int hcreate(size_t nel) {
    if (g_htable.slots != NULL) {
        // The global table owns live ENTRY pointers until explicit hdestroy().
        errno = EBUSY;
        return 0;
    }

    size_t max_items = (nel == 0U) ? 1U : nel;
    size_t pad = max_items / 3U + 1U;
    if (max_items > SIZE_MAX - pad) {
        errno = ENOMEM;
        return 0;
    }

    size_t min_cap = max_items + pad;
    size_t cap = 8U;
    while (cap < min_cap) {
        if (cap > SIZE_MAX / 2U) {
            errno = ENOMEM;
            return 0;
        }
        cap *= 2U;
    }

    htable_slot_t* slots = (htable_slot_t*)calloc(cap, sizeof(*slots));
    if (slots == NULL) {
        errno = ENOMEM;
        return 0;
    }

    g_htable.slots     = slots;
    g_htable.cap       = cap;
    g_htable.count     = 0U;
    g_htable.max_items = max_items;
    return 1;
}

ENTRY* hsearch(ENTRY item, ACTION action) {
    if (g_htable.slots == NULL || item.key == NULL) {
        errno = EINVAL;
        return NULL;
    }
    if (action != FIND && action != ENTER) {
        errno = EINVAL;
        return NULL;
    }

    size_t mask = g_htable.cap - 1U;
    size_t idx  = (size_t)hash_key(item.key) & mask;

    for (size_t probes = 0U; probes < g_htable.cap; probes++) {
        htable_slot_t* slot = &g_htable.slots[idx];
        if (!slot->used) {
            if (action == FIND) {
#ifdef ESRCH
                errno = ESRCH;
#endif
                return NULL;
            }
            if (g_htable.count >= g_htable.max_items) {
                errno = ENOMEM;
                return NULL;
            }
            slot->entry = item;
            slot->used  = 1U;
            g_htable.count++;
            return &slot->entry;
        }
        if (strcmp(slot->entry.key, item.key) == 0) {
            return &slot->entry;
        }
        idx = (idx + 1U) & mask;
    }

    errno = ENOMEM;
    return NULL;
}

void hdestroy(void) {
    free(g_htable.slots);
    g_htable.slots     = NULL;
    g_htable.cap       = 0U;
    g_htable.count     = 0U;
    g_htable.max_items = 0U;
}


// ==============================================================================
// 3. QUEUE OPERATIONS
// ==============================================================================

typedef struct qlink {
    struct qlink* forw;
    struct qlink* back;
} qlink_t;

void insque(void* elem, void* prev) {
    if (elem == NULL) {
        return;
    }
    qlink_t* e = (qlink_t*)elem;
    if (prev == NULL) {
        e->forw = NULL;
        e->back = NULL;
        return;
    }
    qlink_t* p = (qlink_t*)prev;
    e->forw = p->forw;
    e->back = p;
    if (p->forw != NULL) {
        p->forw->back = e;
    }
    p->forw = e;
}

void remque(void* elem) {
    if (elem == NULL) {
        return;
    }
    qlink_t* e = (qlink_t*)elem;
    if (e->back != NULL) {
        e->back->forw = e->forw;
    }
    if (e->forw != NULL) {
        e->forw->back = e->back;
    }
    e->forw = NULL;
    e->back = NULL;
}
