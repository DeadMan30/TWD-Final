/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef bool (*selector_bit_fn_t)(const void *object, int32_t selector);

#define OBJ_SIZE  0x100u
#define FLAGS_OFF 0x18u

struct selector_case {
    const char *label;
    int32_t selector;
    uint32_t flags;
};

/* Reference implementation written independently of the replacement. */
static bool ref_selector_bit_test(const void *object, int32_t selector) {
    uint32_t mask;
    switch (selector) {
    case 1:
        mask = 1u;
        break;
    case 2:
        mask = 2u;
        break;
    case 4:
        mask = 4u;
        break;
    default:
        mask = 0u;
        break;
    }
    return (*(const uint32_t *)((const uint8_t *)object + FLAGS_OFF) & mask) != 0u;
}

/* Deliberately broken mutant: selector 4 tests bit 3 instead of bit 2. */
static bool mutant_case_four_bit3(const void *object, int32_t selector) {
    uint32_t mask;
    switch (selector) {
    case 1:
        mask = 1u;
        break;
    case 2:
        mask = 2u;
        break;
    case 4:
        mask = 8u;
        break;
    default:
        mask = 0u;
        break;
    }
    return (*(const uint32_t *)((const uint8_t *)object + FLAGS_OFF) & mask) != 0u;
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

static void init_object(uint8_t *obj, const struct selector_case *c) {
    memset(obj, 0xa5, OBJ_SIZE);
    memcpy(obj + FLAGS_OFF, &c->flags, sizeof(c->flags));
}

static int run_case(selector_bit_fn_t baseline, const struct selector_case *c,
                    int *mutant_killed) {
    _Alignas(16) uint8_t want[OBJ_SIZE];
    _Alignas(16) uint8_t orig[OBJ_SIZE];
    _Alignas(16) uint8_t got[OBJ_SIZE];
    _Alignas(16) uint8_t mut[OBJ_SIZE];
    _Alignas(16) uint8_t copy[OBJ_SIZE];

    init_object(want, c);
    memcpy(orig, want, sizeof(want));
    memcpy(got, want, sizeof(want));
    memcpy(mut, want, sizeof(want));
    memcpy(copy, want, sizeof(want));

    bool w = ref_selector_bit_test(want, c->selector);
    bool o = baseline(orig, c->selector);
    bool g = twd_engine_selector_bit_test(got, c->selector);
    bool m = mutant_case_four_bit3(mut, c->selector);

    int ok = 1;
    if (memcmp(want, copy, sizeof(want)) != 0 || memcmp(orig, copy, sizeof(copy)) != 0 ||
        memcmp(got, copy, sizeof(copy)) != 0) {
        fprintf(stderr, "FAIL case (%s): object buffer was modified\n", c->label);
        ok = 0;
    }
    if (o != w) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch (%d != %d)\n",
                c->label, (int)o, (int)w);
        ok = 0;
    }
    if (g != w) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch (%d != %d)\n",
                c->label, (int)g, (int)w);
        ok = 0;
    }
    if (m != g) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct selector_case cases[] = {
        {"minus_one_all",        -1,          0xffffffffu},
        {"zero_all",              0,          0xffffffffu},
        {"one_zero",              1,          0x00000000u},
        {"one_bit0",              1,          0x00000001u},
        {"one_bit1",              1,          0x00000002u},
        {"two_bit0",              2,          0x00000001u},
        {"two_bit1",              2,          0x00000002u},
        {"two_high_bit1",         2,          0x80000002u},
        {"one_high_only",         1,          0xfffffffeu},
        {"three_bit2",            3,          0x00000004u},
        {"four_bit2",             4,          0x00000004u},
        {"four_bit3",             4,          0x00000008u},
        {"four_bits2_3",          4,          0x0000000cu},
        {"five_all",              5,          0xffffffffu},
        {"eight_all",             8,          0xffffffffu},
        {"int32_min_all",         INT32_MIN,  0xffffffffu},
        {"int32_max_bit0",        INT32_MAX,  0x00000001u},
        {"two_zero",              2,          0x00000000u},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    selector_bit_fn_t baseline = ref_selector_bit_test;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (selector_bit_fn_t)exec_mem;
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
