/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef uint32_t (*bucket_fn_t)(uint32_t value);

struct bucket_case {
    const char *label;
    uint32_t value;
};

/* Reference implementation written independently of the replacement. */
static uint32_t ref_log2_bucket_u32(uint32_t value) {
    uint32_t code = 8u;

    if (value < 8u) {
        return value;
    }
    while (value >= 0x10u) {
        value = (value + 1u) >> 1;
        code += 8u;
    }
    return code | (value - 8u);
}

/* Deliberately broken mutant: truncates instead of rounding up on odd values. */
static uint32_t mutant_truncating_half(uint32_t value) {
    uint32_t level = 0;

    if (value < 8u) {
        return value;
    }
    while (value >= 0x10u) {
        value >>= 1;
        level++;
    }
    return (8u + level * 8u) | (value - 8u);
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

static int run_case(bucket_fn_t baseline, const struct bucket_case *c, int *mutant_killed) {
    uint32_t want = ref_log2_bucket_u32(c->value);
    uint32_t orig = baseline(c->value);
    uint32_t got = twd_engine_log2_bucket_u32(c->value);
    uint32_t mut = mutant_truncating_half(c->value);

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
    static const struct bucket_case cases[] = {
        {"zero",          0u},
        {"one",           1u},
        {"seven",         7u},
        {"eight",         8u},
        {"nine",          9u},
        {"fifteen",       15u},
        {"sixteen",       16u},
        {"seventeen",     17u},
        {"eighteen",      18u},
        {"nineteen",      19u},
        {"thirty",        30u},
        {"thirty_one",    31u},
        {"thirty_two",    32u},
        {"thirty_three",  33u},
        {"sixty_three",   63u},
        {"sixty_four",    64u},
        {"two_fifty_five", 255u},
        {"two_fifty_six", 256u},
        {"sixteen_bits",  65535u},
        {"seventeen_bits", 65536u},
        {"int32_max",     0x7fffffffu},
        {"high_bit",      0x80000000u},
        {"max_minus_one", 0xfffffffeu},
        {"max",           0xffffffffu},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    bucket_fn_t baseline = ref_log2_bucket_u32;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (bucket_fn_t)exec_mem;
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
