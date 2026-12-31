// File: ./jLibC/src/getopt/getopt.c
// ==============================================================================
// jLibC Command-Line Option Parsing Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements POSIX getopt() (strict non-permuting mode) plus GNU
//              long-option helpers getopt_long() and getopt_long_only().
// ==============================================================================

#include <getopt.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// ==============================================================================
// 0. PARSER STATE
// ==============================================================================

char* optarg = NULL;
int   optind = 1;
int   opterr = 1;
int   optopt = '?';

// Tracks position inside a bundled short-option token (e.g., "-abc").
static char* g_nextchar = NULL;


// ==============================================================================
// 1. INTERNAL HELPERS
// ==============================================================================

// Returns the parsed option value, or -2 when getopt_long_only() should fall
// back to short-option parsing for the current single-dash token.
static int parse_long_option(int argc, char* const argv[], const char* opts,
                             const struct option* longopts, int* longindex,
                             int long_only, int silent, char* name_start) {
    char*  eq       = strchr(name_start, '=');
    size_t name_len = eq ? (size_t)(eq - name_start) : strlen(name_start);

    const char* prog = (argv[0] != NULL) ? argv[0] : "getopt";

    int match_idx = -1;
    int matches   = 0;

    if (name_len > 0U) {
        for (int i = 0; longopts[i].name != NULL; i++) {
            size_t opt_len = strlen(longopts[i].name);
            if (name_len == opt_len &&
                strncmp(name_start, longopts[i].name, name_len) == 0) {
                match_idx = i;
                matches   = 1;
                break; // Exact match always wins over abbreviations.
            }
            if (name_len < opt_len &&
                strncmp(name_start, longopts[i].name, name_len) == 0) {
                match_idx = i;
                matches++;
            }
        }
    }

    if (matches == 0) {
        if (long_only && argv[optind][1] != '-' && eq == NULL &&
            (name_len == 1U || strchr(opts, (unsigned char)name_start[0]) != NULL)) {
            return -2;
        }
        if (!silent && opterr) {
            fprintf(stderr, "%s: unrecognized option '%s'\n", prog, argv[optind]);
        }
        optind++;
        optopt     = 0;
        g_nextchar = NULL;
        return '?';
    }

    if (matches > 1) {
        if (!silent && opterr) {
            fprintf(stderr, "%s: option '%s' is ambiguous\n", prog, argv[optind]);
        }
        optind++;
        optopt     = 0;
        g_nextchar = NULL;
        return '?';
    }

    const struct option* o = &longopts[match_idx];
    optind++;
    g_nextchar = NULL;

    if (o->has_arg == no_argument) {
        if (eq != NULL) {
            if (!silent && opterr) {
                fprintf(stderr, "%s: option '--%s' doesn't allow an argument\n",
                        prog, o->name);
            }
            optopt = o->flag ? 0 : o->val;
            return '?';
        }
        optarg = NULL;
    } else if (o->has_arg == optional_argument) {
        optarg = (eq != NULL) ? (eq + 1) : NULL;
    } else {
        // required_argument
        if (eq != NULL) {
            optarg = eq + 1;
        } else if (optind < argc) {
            optarg = argv[optind++];
        } else {
            if (!silent && opterr) {
                fprintf(stderr, "%s: option '--%s' requires an argument\n",
                        prog, o->name);
            }
            optopt = o->flag ? 0 : o->val;
            return silent ? ':' : '?';
        }
    }

    if (longindex != NULL) {
        *longindex = match_idx;
    }
    if (o->flag != NULL) {
        *o->flag = o->val;
        return 0;
    }
    return o->val;
}

static int getopt_internal(int argc, char* const argv[], const char* optstring,
                           const struct option* longopts, int* longindex,
                           int long_only) {
    optarg = NULL;

    if (!argv || argc <= 0) {
        return -1;
    }
    if (optind <= 0) {
        optind     = 1;
        g_nextchar = NULL;
    }

    const char* opts          = optstring ? optstring : "";
    int         silent        = 0;
    int         return_nonopt = 0;

    if (*opts == '+' || *opts == '-') {
        if (*opts == '-') {
            return_nonopt = 1;
        }
        opts++;
    }
    if (*opts == ':') {
        silent = 1;
        opts++;
    }

    const char* prog = (argv[0] != NULL) ? argv[0] : "getopt";

    if (g_nextchar == NULL || *g_nextchar == '\0') {
        if (optind >= argc || argv[optind] == NULL) {
            return -1;
        }

        char* cur = argv[optind];
        if (cur[0] != '-' || cur[1] == '\0') {
            if (return_nonopt) {
                optarg = argv[optind++];
                return 1;
            }
            return -1;
        }

        if (cur[1] == '-' && cur[2] == '\0') {
            optind++;
            g_nextchar = NULL;
            return -1;
        }

        if (longopts != NULL) {
            if (cur[1] == '-') {
                return parse_long_option(argc, argv, opts, longopts, longindex,
                                         long_only, silent, cur + 2);
            }
            if (long_only) {
                int rc = parse_long_option(argc, argv, opts, longopts, longindex,
                                           long_only, silent, cur + 1);
                if (rc != -2) {
                    return rc;
                }
            }
        }

        g_nextchar = cur + 1;
    }

    char c = *g_nextchar++;
    if (*g_nextchar == '\0') {
        optind++;
        g_nextchar = NULL;
    }

    const char* spec = (c != ':') ? strchr(opts, (unsigned char)c) : NULL;
    if (!spec) {
        optopt = (unsigned char)c;
        if (!silent && opterr) {
            fprintf(stderr, "%s: invalid option -- '%c'\n", prog, c);
        }
        return '?';
    }

    if (spec[1] == ':') {
        if (spec[2] == ':') {
            // Optional argument: only accepted when attached in the same token.
            if (g_nextchar != NULL) {
                optarg = g_nextchar;
                optind++;
                g_nextchar = NULL;
            } else {
                optarg = NULL;
            }
        } else {
            // Required argument: attached text or the next argv element.
            if (g_nextchar != NULL) {
                optarg = g_nextchar;
                optind++;
                g_nextchar = NULL;
            } else if (optind < argc) {
                optarg = argv[optind++];
            } else {
                optopt = (unsigned char)c;
                if (!silent && opterr) {
                    fprintf(stderr, "%s: option requires an argument -- '%c'\n",
                            prog, c);
                }
                return silent ? ':' : '?';
            }
        }
    }

    return (unsigned char)c;
}


// ==============================================================================
// 2. PUBLIC API
// ==============================================================================

int getopt(int argc, char* const argv[], const char* optstring) {
    return getopt_internal(argc, argv, optstring, NULL, NULL, 0);
}

int getopt_long(int argc, char* const argv[], const char* optstring,
                const struct option* longopts, int* longindex) {
    return getopt_internal(argc, argv, optstring, longopts, longindex, 0);
}

int getopt_long_only(int argc, char* const argv[], const char* optstring,
                     const struct option* longopts, int* longindex) {
    return getopt_internal(argc, argv, optstring, longopts, longindex, 1);
}