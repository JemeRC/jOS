// File: ./jLibC/src/assert/assert.c
// ==============================================================================
// jLibC Diagnostic Assertions Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements the runtime failure hook invoked by assert() when an
//              expression evaluates to false.
// ==============================================================================

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

// ==============================================================================
// 0. ASSERTION FAILURE HOOK
// ==============================================================================

JOS_JLIBC_NORETURN void __jlibc_assert_fail(const char* expr,
                                            const char* file,
                                            int line,
                                            const char* func) {
    if (func && func[0] != '\0') {
        fprintf(stderr, "Assertion failed: %s (%s: %s: %d)\n",
                expr ? expr : "<expr>",
                file ? file : "<file>",
                func,
                line);
    } else {
        fprintf(stderr, "Assertion failed: %s (%s: %d)\n",
                expr ? expr : "<expr>",
                file ? file : "<file>",
                line);
    }
    fflush(stderr);
    abort();
}