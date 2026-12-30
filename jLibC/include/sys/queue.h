// File: ./jLibC/include/sys/queue.h
// ==============================================================================
// jLibC BSD Intrusive Queue & List Macros Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements BSD singly-linked lists (SLIST), doubly-linked lists
//              (LIST), singly-linked tail queues (STAILQ), and doubly-linked
//              tail queues (TAILQ) with safe traversal and swap helpers.
// ==============================================================================

#ifndef JOS_JLIBC_SYS_QUEUE_H
#define JOS_JLIBC_SYS_QUEUE_H

#include <stddef.h>

// ==============================================================================
// 0. SINGLY-LINKED LISTS (SLIST)
// ==============================================================================

#define SLIST_HEAD(name, type)                                                 \
    struct name {                                                              \
        struct type* slh_first;                                                \
    }

#define SLIST_HEAD_INITIALIZER(head) { NULL }

#define SLIST_ENTRY(type)                                                      \
    struct {                                                                   \
        struct type* sle_next;                                                 \
    }

#define SLIST_FIRST(head)        ((head)->slh_first)
#define SLIST_END(head)          NULL
#define SLIST_EMPTY(head)        ((head)->slh_first == NULL)
#define SLIST_NEXT(elm, field)   ((elm)->field.sle_next)

#define SLIST_INIT(head) do {                                                  \
    SLIST_FIRST((head)) = NULL;                                                \
} while (0)

#define SLIST_INSERT_AFTER(slistelm, elm, field) do {                          \
    (elm)->field.sle_next = (slistelm)->field.sle_next;                        \
    (slistelm)->field.sle_next = (elm);                                        \
} while (0)

#define SLIST_INSERT_HEAD(head, elm, field) do {                               \
    (elm)->field.sle_next = (head)->slh_first;                                 \
    (head)->slh_first = (elm);                                                 \
} while (0)

#define SLIST_REMOVE_HEAD(head, field) do {                                    \
    (head)->slh_first = (head)->slh_first->field.sle_next;                     \
} while (0)

#define SLIST_REMOVE_AFTER(elm, field) do {                                    \
    (elm)->field.sle_next = (elm)->field.sle_next->field.sle_next;             \
} while (0)

#define SLIST_REMOVE(head, elm, type, field) do {                              \
    if ((head)->slh_first == (elm)) {                                          \
        SLIST_REMOVE_HEAD((head), field);                                      \
    } else {                                                                   \
        struct type* _jlibc_cur = (head)->slh_first;                           \
        while (_jlibc_cur->field.sle_next != (elm))                            \
            _jlibc_cur = _jlibc_cur->field.sle_next;                           \
        SLIST_REMOVE_AFTER(_jlibc_cur, field);                                 \
    }                                                                          \
} while (0)

#define SLIST_FOREACH(var, head, field)                                        \
    for ((var) = SLIST_FIRST((head));                                          \
         (var) != NULL;                                                        \
         (var) = SLIST_NEXT((var), field))

#define SLIST_FOREACH_SAFE(var, head, field, tvar)                             \
    for ((var) = SLIST_FIRST((head));                                          \
         (var) != NULL && (((tvar) = SLIST_NEXT((var), field)), 1);            \
         (var) = (tvar))

#define SLIST_SWAP(head1, head2, type) do {                                    \
    struct type* _jlibc_tmp = SLIST_FIRST((head1));                            \
    SLIST_FIRST((head1)) = SLIST_FIRST((head2));                               \
    SLIST_FIRST((head2)) = _jlibc_tmp;                                         \
} while (0)


// ==============================================================================
// 1. DOUBLY-LINKED LISTS (LIST)
// ==============================================================================

#define LIST_HEAD(name, type)                                                  \
    struct name {                                                              \
        struct type* lh_first;                                                 \
    }

#define LIST_HEAD_INITIALIZER(head) { NULL }

#define LIST_ENTRY(type)                                                       \
    struct {                                                                   \
        struct type*  le_next;                                                 \
        struct type** le_prev;                                                 \
    }

#define LIST_FIRST(head)         ((head)->lh_first)
#define LIST_END(head)           NULL
#define LIST_EMPTY(head)         ((head)->lh_first == NULL)
#define LIST_NEXT(elm, field)    ((elm)->field.le_next)

#define LIST_PREV(elm, head, type, field)                                      \
    ((elm)->field.le_prev == &(head)->lh_first ? NULL :                        \
     ((struct type*)(void*)((char*)((elm)->field.le_prev) -                    \
      offsetof(struct type, field))))

#define LIST_INIT(head) do {                                                   \
    LIST_FIRST((head)) = NULL;                                                 \
} while (0)

#define LIST_INSERT_AFTER(listelm, elm, field) do {                            \
    if (((elm)->field.le_next = (listelm)->field.le_next) != NULL)             \
        (listelm)->field.le_next->field.le_prev = &(elm)->field.le_next;       \
    (listelm)->field.le_next = (elm);                                          \
    (elm)->field.le_prev = &(listelm)->field.le_next;                          \
} while (0)

#define LIST_INSERT_BEFORE(listelm, elm, field) do {                           \
    (elm)->field.le_prev = (listelm)->field.le_prev;                           \
    (elm)->field.le_next = (listelm);                                          \
    *(listelm)->field.le_prev = (elm);                                         \
    (listelm)->field.le_prev = &(elm)->field.le_next;                          \
} while (0)

#define LIST_INSERT_HEAD(head, elm, field) do {                                \
    if (((elm)->field.le_next = (head)->lh_first) != NULL)                     \
        (head)->lh_first->field.le_prev = &(elm)->field.le_next;               \
    (head)->lh_first = (elm);                                                  \
    (elm)->field.le_prev = &(head)->lh_first;                                  \
} while (0)

#define LIST_REMOVE(elm, field) do {                                           \
    if ((elm)->field.le_next != NULL)                                          \
        (elm)->field.le_next->field.le_prev = (elm)->field.le_prev;            \
    *(elm)->field.le_prev = (elm)->field.le_next;                              \
} while (0)

#define LIST_REPLACE(elm, elm2, field) do {                                    \
    if (((elm2)->field.le_next = (elm)->field.le_next) != NULL)                \
        (elm2)->field.le_next->field.le_prev = &(elm2)->field.le_next;         \
    (elm2)->field.le_prev = (elm)->field.le_prev;                              \
    *(elm2)->field.le_prev = (elm2);                                           \
} while (0)

#define LIST_FOREACH(var, head, field)                                         \
    for ((var) = LIST_FIRST((head));                                           \
         (var) != NULL;                                                        \
         (var) = LIST_NEXT((var), field))

#define LIST_FOREACH_SAFE(var, head, field, tvar)                              \
    for ((var) = LIST_FIRST((head));                                           \
         (var) != NULL && (((tvar) = LIST_NEXT((var), field)), 1);             \
         (var) = (tvar))

#define LIST_SWAP(head1, head2, type, field) do {                              \
    struct type* _jlibc_tmp = (head1)->lh_first;                               \
    (head1)->lh_first = (head2)->lh_first;                                     \
    (head2)->lh_first = _jlibc_tmp;                                            \
    if ((head1)->lh_first != NULL)                                             \
        (head1)->lh_first->field.le_prev = &(head1)->lh_first;                 \
    if ((head2)->lh_first != NULL)                                             \
        (head2)->lh_first->field.le_prev = &(head2)->lh_first;                 \
} while (0)


// ==============================================================================
// 2. SINGLY-LINKED TAIL QUEUES (STAILQ)
// ==============================================================================

#define STAILQ_HEAD(name, type)                                                \
    struct name {                                                              \
        struct type*  stqh_first;                                              \
        struct type** stqh_last;                                               \
    }

#define STAILQ_HEAD_INITIALIZER(head) { NULL, &(head).stqh_first }

#define STAILQ_ENTRY(type)                                                     \
    struct {                                                                   \
        struct type* stqe_next;                                                \
    }

#define STAILQ_FIRST(head)       ((head)->stqh_first)
#define STAILQ_END(head)         NULL
#define STAILQ_EMPTY(head)       ((head)->stqh_first == NULL)
#define STAILQ_NEXT(elm, field)  ((elm)->field.stqe_next)

#define STAILQ_LAST(head, type, field)                                         \
    (STAILQ_EMPTY((head)) ? NULL :                                             \
     ((struct type*)(void*)((char*)((head)->stqh_last) -                       \
      offsetof(struct type, field))))

#define STAILQ_INIT(head) do {                                                 \
    (head)->stqh_first = NULL;                                                 \
    (head)->stqh_last  = &(head)->stqh_first;                                  \
} while (0)

#define STAILQ_INSERT_HEAD(head, elm, field) do {                              \
    if (((elm)->field.stqe_next = (head)->stqh_first) == NULL)                 \
        (head)->stqh_last = &(elm)->field.stqe_next;                           \
    (head)->stqh_first = (elm);                                                \
} while (0)

#define STAILQ_INSERT_TAIL(head, elm, field) do {                              \
    (elm)->field.stqe_next = NULL;                                             \
    *(head)->stqh_last = (elm);                                                \
    (head)->stqh_last = &(elm)->field.stqe_next;                               \
} while (0)

#define STAILQ_INSERT_AFTER(head, listelm, elm, field) do {                    \
    if (((elm)->field.stqe_next = (listelm)->field.stqe_next) == NULL)         \
        (head)->stqh_last = &(elm)->field.stqe_next;                           \
    (listelm)->field.stqe_next = (elm);                                        \
} while (0)

#define STAILQ_REMOVE_HEAD(head, field) do {                                   \
    (head)->stqh_first = (head)->stqh_first->field.stqe_next;                  \
    if ((head)->stqh_first == NULL)                                            \
        (head)->stqh_last = &(head)->stqh_first;                               \
} while (0)

#define STAILQ_REMOVE_AFTER(head, elm, field) do {                             \
    (elm)->field.stqe_next = (elm)->field.stqe_next->field.stqe_next;          \
    if ((elm)->field.stqe_next == NULL)                                        \
        (head)->stqh_last = &(elm)->field.stqe_next;                           \
} while (0)

#define STAILQ_REMOVE(head, elm, type, field) do {                             \
    if ((head)->stqh_first == (elm)) {                                         \
        STAILQ_REMOVE_HEAD((head), field);                                     \
    } else {                                                                   \
        struct type* _jlibc_cur = (head)->stqh_first;                          \
        while (_jlibc_cur->field.stqe_next != (elm))                           \
            _jlibc_cur = _jlibc_cur->field.stqe_next;                          \
        STAILQ_REMOVE_AFTER((head), _jlibc_cur, field);                        \
    }                                                                          \
} while (0)

#define STAILQ_CONCAT(head1, head2) do {                                       \
    if (!STAILQ_EMPTY((head2))) {                                              \
        *(head1)->stqh_last = (head2)->stqh_first;                             \
        (head1)->stqh_last  = (head2)->stqh_last;                              \
        STAILQ_INIT((head2));                                                  \
    }                                                                          \
} while (0)

#define STAILQ_FOREACH(var, head, field)                                       \
    for ((var) = STAILQ_FIRST((head));                                         \
         (var) != NULL;                                                        \
         (var) = STAILQ_NEXT((var), field))

#define STAILQ_FOREACH_SAFE(var, head, field, tvar)                            \
    for ((var) = STAILQ_FIRST((head));                                         \
         (var) != NULL && (((tvar) = STAILQ_NEXT((var), field)), 1);           \
         (var) = (tvar))

#define STAILQ_SWAP(head1, head2, type) do {                                   \
    struct type*  _jlibc_first = (head1)->stqh_first;                          \
    struct type** _jlibc_last  = (head1)->stqh_last;                           \
    (head1)->stqh_first = (head2)->stqh_first;                                 \
    (head1)->stqh_last  = (head2)->stqh_last;                                  \
    (head2)->stqh_first = _jlibc_first;                                        \
    (head2)->stqh_last  = _jlibc_last;                                         \
    if (STAILQ_EMPTY((head1)))                                                 \
        (head1)->stqh_last = &(head1)->stqh_first;                             \
    if (STAILQ_EMPTY((head2)))                                                 \
        (head2)->stqh_last = &(head2)->stqh_first;                             \
} while (0)


// ==============================================================================
// 3. DOUBLY-LINKED TAIL QUEUES (TAILQ)
// ==============================================================================

#define TAILQ_HEAD(name, type)                                                 \
    struct name {                                                              \
        struct type*  tqh_first;                                               \
        struct type** tqh_last;                                                \
    }

#define TAILQ_HEAD_INITIALIZER(head) { NULL, &(head).tqh_first }

#define TAILQ_ENTRY(type)                                                      \
    struct {                                                                   \
        struct type*  tqe_next;                                                \
        struct type** tqe_prev;                                                \
    }

#define TAILQ_FIRST(head)        ((head)->tqh_first)
#define TAILQ_END(head)          NULL
#define TAILQ_EMPTY(head)        ((head)->tqh_first == NULL)
#define TAILQ_NEXT(elm, field)   ((elm)->field.tqe_next)

#define TAILQ_LAST(head, headname)                                             \
    (*(((struct headname*)(void*)((head)->tqh_last))->tqh_last))

#define TAILQ_PREV(elm, headname, field)                                       \
    (*(((struct headname*)(void*)((elm)->field.tqe_prev))->tqh_last))

#define TAILQ_INIT(head) do {                                                  \
    (head)->tqh_first = NULL;                                                  \
    (head)->tqh_last  = &(head)->tqh_first;                                    \
} while (0)

#define TAILQ_INSERT_HEAD(head, elm, field) do {                               \
    if (((elm)->field.tqe_next = (head)->tqh_first) != NULL)                   \
        (head)->tqh_first->field.tqe_prev = &(elm)->field.tqe_next;            \
    else                                                                       \
        (head)->tqh_last = &(elm)->field.tqe_next;                             \
    (head)->tqh_first = (elm);                                                 \
    (elm)->field.tqe_prev = &(head)->tqh_first;                                \
} while (0)

#define TAILQ_INSERT_TAIL(head, elm, field) do {                               \
    (elm)->field.tqe_next = NULL;                                              \
    (elm)->field.tqe_prev = (head)->tqh_last;                                  \
    *(head)->tqh_last = (elm);                                                 \
    (head)->tqh_last = &(elm)->field.tqe_next;                                 \
} while (0)

#define TAILQ_INSERT_AFTER(head, listelm, elm, field) do {                     \
    if (((elm)->field.tqe_next = (listelm)->field.tqe_next) != NULL)           \
        (elm)->field.tqe_next->field.tqe_prev = &(elm)->field.tqe_next;        \
    else                                                                       \
        (head)->tqh_last = &(elm)->field.tqe_next;                             \
    (listelm)->field.tqe_next = (elm);                                         \
    (elm)->field.tqe_prev = &(listelm)->field.tqe_next;                        \
} while (0)

#define TAILQ_INSERT_BEFORE(listelm, elm, field) do {                          \
    (elm)->field.tqe_prev = (listelm)->field.tqe_prev;                         \
    (elm)->field.tqe_next = (listelm);                                         \
    *(listelm)->field.tqe_prev = (elm);                                        \
    (listelm)->field.tqe_prev = &(elm)->field.tqe_next;                        \
} while (0)

#define TAILQ_REMOVE(head, elm, field) do {                                    \
    if ((elm)->field.tqe_next != NULL)                                         \
        (elm)->field.tqe_next->field.tqe_prev = (elm)->field.tqe_prev;         \
    else                                                                       \
        (head)->tqh_last = (elm)->field.tqe_prev;                              \
    *(elm)->field.tqe_prev = (elm)->field.tqe_next;                            \
} while (0)

#define TAILQ_REPLACE(head, elm, elm2, field) do {                             \
    if (((elm2)->field.tqe_next = (elm)->field.tqe_next) != NULL)              \
        (elm2)->field.tqe_next->field.tqe_prev = &(elm2)->field.tqe_next;      \
    else                                                                       \
        (head)->tqh_last = &(elm2)->field.tqe_next;                            \
    (elm2)->field.tqe_prev = (elm)->field.tqe_prev;                            \
    *(elm2)->field.tqe_prev = (elm2);                                          \
} while (0)

#define TAILQ_CONCAT(head1, head2, field) do {                                 \
    if (!TAILQ_EMPTY((head2))) {                                               \
        *(head1)->tqh_last = (head2)->tqh_first;                               \
        (head2)->tqh_first->field.tqe_prev = (head1)->tqh_last;                \
        (head1)->tqh_last = (head2)->tqh_last;                                 \
        TAILQ_INIT((head2));                                                   \
    }                                                                          \
} while (0)

#define TAILQ_FOREACH(var, head, field)                                        \
    for ((var) = TAILQ_FIRST((head));                                          \
         (var) != NULL;                                                        \
         (var) = TAILQ_NEXT((var), field))

#define TAILQ_FOREACH_SAFE(var, head, field, tvar)                             \
    for ((var) = TAILQ_FIRST((head));                                          \
         (var) != NULL && (((tvar) = TAILQ_NEXT((var), field)), 1);            \
         (var) = (tvar))

#define TAILQ_FOREACH_REVERSE(var, head, headname, field)                      \
    for ((var) = TAILQ_LAST((head), headname);                                 \
         (var) != NULL;                                                        \
         (var) = TAILQ_PREV((var), headname, field))

#define TAILQ_FOREACH_REVERSE_SAFE(var, head, headname, field, tvar)           \
    for ((var) = TAILQ_LAST((head), headname);                                 \
         (var) != NULL && (((tvar) = TAILQ_PREV((var), headname, field)), 1);  \
         (var) = (tvar))

#define TAILQ_SWAP(head1, head2, type, field) do {                             \
    struct type*  _jlibc_first = (head1)->tqh_first;                           \
    struct type** _jlibc_last  = (head1)->tqh_last;                            \
    (head1)->tqh_first = (head2)->tqh_first;                                   \
    (head1)->tqh_last  = (head2)->tqh_last;                                    \
    (head2)->tqh_first = _jlibc_first;                                         \
    (head2)->tqh_last  = _jlibc_last;                                          \
    if ((head1)->tqh_first != NULL)                                            \
        (head1)->tqh_first->field.tqe_prev = &(head1)->tqh_first;              \
    else                                                                       \
        (head1)->tqh_last = &(head1)->tqh_first;                               \
    if ((head2)->tqh_first != NULL)                                            \
        (head2)->tqh_first->field.tqe_prev = &(head2)->tqh_first;              \
    else                                                                       \
        (head2)->tqh_last = &(head2)->tqh_first;                               \
} while (0)

#endif