/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef int32_t (*flag_fn_t)(int32_t a, int32_t b);

struct flag_case {
    const char *label;
    int32_t a;
    int32_t b;
};

/* Reference implementation written independently of the replacement. */
static int32_t ref_flag_select_3_4(int32_t a, int32_t b) {
    if (a != 0 && b < 2) {
        return 3;
    }
    return 4;
}

/* Deliberately broken mutant: treats b == 2 as still inside the low range. */
static int32_t mutant_includes_two(int32_t a, int32_t b) {
    if (a != 0 && b <= 2) {
        return 3;
    }
    return 4;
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

static int run_case(flag_fn_t baseline, const struct flag_case *c, int *mutant_killed) {
    int32_t want = ref_flag_select_3_4(c->a, c->b);
    int32_t orig = baseline(c->a, c->b);
    int32_t got = twd_engine_flag_select_3_4(c->a, c->b);
    int32_t mut = mutant_includes_two(c->a, c->b);

    int ok = 1;
    if (orig != want) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch (%d != %d)\n",
                c->label, orig, want);
        ok = 0;
    }
    if (got != want) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch (%d != %d)\n",
                c->label, got, want);
        ok = 0;
    }
    if (mut != got) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct flag_case cases[] = {
        {"min_min",        INT32_MIN, INT32_MIN},
        {"min_zero",       INT32_MIN, 0},
        {"min_two",        INT32_MIN, 2},
        {"neg1_neg1",      -1,        -1},
        {"neg1_zero",      -1,        0},
        {"neg1_one",       -1,        1},
        {"neg1_two",       -1,        2},
        {"neg1_three",     -1,        3},
        {"zero_min",       0,         INT32_MIN},
        {"zero_zero",      0,         0},
        {"zero_one",       0,         1},
        {"zero_two",       0,         2},
        {"zero_three",     0,         3},
        {"one_neg1",       1,         -1},
        {"one_zero",       1,         0},
        {"one_one",        1,         1},
        {"one_two",        1,         2},
        {"one_three",      1,         3},
        {"one_max",        1,         INT32_MAX},
        {"max_zero",       INT32_MAX, 0},
        {"max_two",        INT32_MAX, 2},
        {"max_max",        INT32_MAX, INT32_MAX},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    flag_fn_t baseline = ref_flag_select_3_4;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (flag_fn_t)exec_mem;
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
