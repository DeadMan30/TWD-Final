/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef int32_t (*expand_fn_t)(int32_t code);

struct expand_case {
    const char *label;
    int32_t code;
};

/* Reference implementation written independently of the replacement. */
static int32_t ref_log2_bucket_expand_u32(int32_t code) {
    uint32_t bits = (uint32_t)code;
    uint32_t exp = (bits >> 3) & 0x1fu;
    uint32_t value;
    uint32_t i;

    if (exp == 0u) {
        return code;
    }
    value = (bits & 7u) + 8u;
    for (i = 1u; i < exp; i++) {
        value <<= 1;
    }
    return (int32_t)value;
}

/* Deliberately broken mutant: shifts by the raw exponent instead of exp - 1. */
static int32_t mutant_shift_by_exp(int32_t code) {
    uint32_t bits = (uint32_t)code;
    uint32_t exp = (bits >> 3) & 0x1fu;

    if (exp == 0u) {
        return code;
    }
    return (int32_t)(((bits & 7u) + 8u) << exp);
}

#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
static void *load_exec_code(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "failed to open machine code file: %s\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz <= 0 || sz > 65536 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    void *mem = VirtualAlloc(NULL, (SIZE_T)sz, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!mem) {
        fclose(f);
        return NULL;
    }
    if (fread(mem, 1, (size_t)sz, f) != (size_t)sz) {
        VirtualFree(mem, 0, MEM_RELEASE);
        fclose(f);
        return NULL;
    }
    fclose(f);
    FlushInstructionCache(GetCurrentProcess(), mem, (SIZE_T)sz);
    return mem;
}
#endif

static int run_case(expand_fn_t baseline, const struct expand_case *c, int *mutant_killed) {
    int32_t want = ref_log2_bucket_expand_u32(c->code);
    int32_t orig = baseline(c->code);
    int32_t got = twd_engine_log2_bucket_expand_u32(c->code);
    int32_t mut = mutant_shift_by_exp(c->code);

    int ok = 1;
    if (orig != want) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch (%08x != %08x)\n",
                c->label, (unsigned)orig, (unsigned)want);
        ok = 0;
    }
    if (got != want) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch (%08x != %08x)\n",
                c->label, (unsigned)got, (unsigned)want);
        ok = 0;
    }
    if (mut != got) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct expand_case cases[] = {
        {"int32_min",     INT32_MIN},
        {"negative_8",    -8},
        {"negative_1",    -1},
        {"zero",          0},
        {"one",           1},
        {"seven",         7},
        {"eight",         8},
        {"nine",          9},
        {"fifteen",       15},
        {"sixteen",       16},
        {"seventeen",     17},
        {"twenty_three",  23},
        {"twenty_four",   24},
        {"twenty_five",   25},
        {"thirty_one",    31},
        {"thirty_two",    32},
        {"thirty_three",  33},
        {"denormal_100",  0x100},
        {"denormal_104",  0x104},
        {"high_pattern",  0x7ffffff8},
        {"int32_max",     INT32_MAX},
        {"mixed",         0x12345678},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    expand_fn_t baseline = ref_log2_bucket_expand_u32;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (expand_fn_t)exec_mem;
        live_orig = 1;
    }
#else
    (void)argc;
    (void)argv;
#endif

    for (int i = 0; i < total; i++) {
        if (run_case(baseline, &cases[i], &mutant_killed)) {
            passed++;
        } else {
            failed++;
        }
    }

#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    if (exec_mem) {
        VirtualFree(exec_mem, 0, MEM_RELEASE);
    }
#endif

    printf("VERIF_RESULT total=%d passed=%d failed=%d mutant_killed=%d mode=%s\n",
           total, passed, failed, mutant_killed,
           live_orig ? "x86_64_live_exe" : "ci_reference");

    if (failed != 0 || passed != total || !mutant_killed) {
        return 1;
    }
    return 0;
}
