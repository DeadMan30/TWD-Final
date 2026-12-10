/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef bool (*bitset_fn_t)(const uint32_t *bits, uint32_t index);

struct bitset_case {
    const char *label;
    uint32_t index;
};

/* Reference implementation written independently of the replacement. */
static bool ref_bitset_test(const uint32_t *bits, uint32_t index) {
    uint32_t word = bits[index >> 5];
    uint32_t bit = index & 31u;

    return ((word >> bit) & 1u) != 0u;
}

/* Deliberately broken mutant: selects the word with a 6-bit index. */
static bool mutant_word_shift_six(const uint32_t *bits, uint32_t index) {
    uint32_t word = bits[index >> 6];
    uint32_t bit = index & 31u;

    return ((word >> bit) & 1u) != 0u;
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

static int run_case(bitset_fn_t baseline, const uint32_t *bits,
                    const struct bitset_case *c, int *mutant_killed) {
    bool want = ref_bitset_test(bits, c->index);
    bool orig = baseline(bits, c->index);
    bool got = twd_engine_bitset_test(bits, c->index);
    bool mut = mutant_word_shift_six(bits, c->index);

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
    static const uint32_t bits[8] = {
        0x80000001u, 0x00000006u, 0x00010000u, 0x00000000u,
        0xffffffffu, 0x00000000u, 0x40000000u, 0x00000002u,
    };
    static const struct bitset_case cases[] = {
        {"index_0",      0u},
        {"index_1",      1u},
        {"index_7",      7u},
        {"index_15",     15u},
        {"index_31",     31u},
        {"index_32",     32u},
        {"index_33",     33u},
        {"index_63",     63u},
        {"index_64",     64u},
        {"index_96",     96u},
        {"index_127",    127u},
        {"index_128",    128u},
        {"index_129",    129u},
        {"index_159",    159u},
        {"index_160",    160u},
        {"index_191",    191u},
        {"index_192",    192u},
        {"index_223",    223u},
        {"index_255",    255u},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    bitset_fn_t baseline = ref_bitset_test;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (bitset_fn_t)exec_mem;
        live_orig = 1;
    }
#else
    (void)argc;
    (void)argv;
#endif

    for (int i = 0; i < total; i++) {
        if (run_case(baseline, bits, &cases[i], &mutant_killed)) {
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
