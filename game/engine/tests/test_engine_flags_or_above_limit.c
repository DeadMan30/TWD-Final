/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef bool (*flag_fn_t)(uint32_t flags, uint32_t limit, uint32_t value);

struct flag_case {
    const char *label;
    uint32_t flags;
    uint32_t limit;
    uint32_t value;
};

/* Reference implementation written independently of the replacement. */
static bool ref_flags_or_above_limit(uint32_t flags, uint32_t limit, uint32_t value) {
    if ((flags & ~4u) == 0u) {
        return true;
    }
    return value > limit;
}

/* Deliberately broken mutant: uses >= instead of > for the bound check. */
static bool mutant_inclusive_bound(uint32_t flags, uint32_t limit, uint32_t value) {
    if ((flags & ~4u) == 0u) {
        return true;
    }
    return value >= limit;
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
    bool want = ref_flags_or_above_limit(c->flags, c->limit, c->value);
    bool orig = baseline(c->flags, c->limit, c->value);
    bool got = twd_engine_flags_or_above_limit(c->flags, c->limit, c->value);
    bool mut = mutant_inclusive_bound(c->flags, c->limit, c->value);

    int ok = 1;
    if (orig != want) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch (%d != %d)\n",
                c->label, (int)orig, (int)want);
        ok = 0;
    }
    if (got != want) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch (%d != %d)\n",
                c->label, (int)got, (int)want);
        ok = 0;
    }
    if (mut != got) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct flag_case cases[] = {
        {"zero_flag_equal",      0u,          0u,          0u},
        {"zero_flag_above",      0u,          0u,          1u},
        {"bit2_equal",           4u,          100u,        100u},
        {"bit2_below",           4u,          100u,        99u},
        {"bit2_above",           4u,          100u,        101u},
        {"bit0_present",         1u,          100u,        101u},
        {"bit3_present",         8u,          100u,        101u},
        {"flags_fffffffb",       0xfffffffbu, 100u,        101u},
        {"all_flags",            0xffffffffu, 100u,        101u},
        {"limit_max_value_max",  1u,          0xffffffffu, 0xffffffffu},
        {"limit_max_value_low",  1u,          0xffffffffu, 0u},
        {"limit_zero_value_max", 5u,          0u,          0xffffffffu},
        {"limit_large",          0u,          0xfffffffeu, 0xffffffffu},
        {"flags_six",            6u,          7u,          8u},
        {"flags_five",           5u,          7u,          7u},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    flag_fn_t baseline = ref_flags_or_above_limit;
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
