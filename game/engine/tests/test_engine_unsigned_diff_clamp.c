/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef uint64_t (*clamp_fn_t)(uint64_t value, uint64_t base, uint64_t limit);

struct clamp_case {
    const char *label;
    uint64_t value;
    uint64_t base;
    uint64_t limit;
    uint64_t expected;
};

/*
 * Reference implementation, deliberately structured differently from the
 * replacement: the subtraction is performed as addition of the two's
 * complement, and the cap selection is written as early returns.
 */
static uint64_t ref_unsigned_diff_clamp(uint64_t value, uint64_t base, uint64_t limit) {
    uint64_t diff;
    if (base > value) {
        diff = 0;
    } else {
        diff = value + (~base + 1u);
    }
    if (limit == 0u) {
        return diff;
    }
    if (limit < diff) {
        return limit;
    }
    return diff;
}

/*
 * Deliberately broken mutant: treats a zero limit as "cap at zero" instead of
 * "no cap". The limit-zero cases below must kill it.
 */
static uint64_t mutant_zero_limit_caps(uint64_t value, uint64_t base, uint64_t limit) {
    uint64_t diff = value - base;
    if (value < base) {
        diff = 0;
    }
    if (diff > limit) {
        diff = limit;
    }
    return diff;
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

static int run_case(clamp_fn_t baseline, const struct clamp_case *c, int *mutant_killed) {
    uint64_t want = ref_unsigned_diff_clamp(c->value, c->base, c->limit);
    uint64_t orig = baseline(c->value, c->base, c->limit);
    uint64_t got = twd_engine_unsigned_diff_clamp(c->value, c->base, c->limit);
    uint64_t mut = mutant_zero_limit_caps(c->value, c->base, c->limit);

    int ok = 1;
    if (want != c->expected) {
        fprintf(stderr, "FAIL case (%s): reference/expected mismatch (%llx != %llx)\n",
                c->label, (unsigned long long)want, (unsigned long long)c->expected);
        ok = 0;
    }
    if (orig != want) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch (%llx != %llx)\n",
                c->label, (unsigned long long)orig, (unsigned long long)want);
        ok = 0;
    }
    if (got != want) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch (%llx != %llx)\n",
                c->label, (unsigned long long)got, (unsigned long long)want);
        ok = 0;
    }
    if (mut != got) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct clamp_case cases[] = {
        {"value_below_base",         100u,  200u,  500u,  0u},
        {"value_equals_base",        200u,  200u,  500u,  0u},
        {"diff_under_limit",         250u,  200u,  100u,  50u},
        {"diff_equals_limit",        300u,  200u,  100u,  100u},
        {"diff_over_limit",          1000u, 200u,  100u,  100u},
        {"limit_one",                202u,  200u,  1u,    1u},
        {"limit_zero_no_cap",        UINT64_MAX, 0u, 0u, UINT64_MAX},
        {"limit_zero_wrap",          UINT64_MAX, 1u, 0u, UINT64_MAX - 1u},
        {"limit_zero_below_base",    0u,    UINT64_MAX, 0u, 0u},
        {"all_max",                  UINT64_MAX, UINT64_MAX, UINT64_MAX, 0u},
        {"diff_one_below_limit",     300u,  201u,  100u,  99u},
        {"diff_equals_max_limit",    UINT64_MAX, 0u, UINT64_MAX, UINT64_MAX},
        {"diff_over_max_minus_one",  UINT64_MAX, 0u, UINT64_MAX - 1u, UINT64_MAX - 1u},
        {"limit_greater_than_diff",  1000u, 0u,    UINT64_MAX, 1000u},
        {"high_bit_boundary",        UINT64_C(0x8000000000000000),
                                     UINT64_C(0x7fffffffffffffff), 1u, 1u},
        {"value_zero_base_one",      0u,    1u,    UINT64_MAX, 0u},
        {"base_high_value_low",      UINT64_C(0x7fffffffffffffff),
                                     UINT64_C(0x8000000000000000), UINT64_MAX, 0u},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    clamp_fn_t baseline = ref_unsigned_diff_clamp;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (clamp_fn_t)exec_mem;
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
