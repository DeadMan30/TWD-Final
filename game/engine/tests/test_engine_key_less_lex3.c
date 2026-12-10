/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef bool (*key_less_fn_t)(const twd_engine_key3_t *a, const twd_engine_key3_t *b);

struct key_case {
    const char *label;
    twd_engine_key3_t a;
    twd_engine_key3_t b;
};

/* Reference implementation written independently of the replacement. */
static bool ref_key_less_lex3(const twd_engine_key3_t *a, const twd_engine_key3_t *b) {
    if (a->key != b->key) {
        return a->key < b->key;
    }
    if (a->lo != b->lo) {
        return a->lo < b->lo;
    }
    if (a->hi != b->hi) {
        return a->hi < b->hi;
    }
    return false;
}

/* Deliberately broken mutant: compares the first field as unsigned. */
static bool mutant_unsigned_key(const twd_engine_key3_t *a, const twd_engine_key3_t *b) {
    if ((uint32_t)a->key != (uint32_t)b->key) {
        return (uint32_t)a->key < (uint32_t)b->key;
    }
    if (a->lo != b->lo) {
        return a->lo < b->lo;
    }
    if (a->hi != b->hi) {
        return a->hi < b->hi;
    }
    return false;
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

static int run_case(key_less_fn_t baseline, const struct key_case *c, int *mutant_killed) {
    bool want = ref_key_less_lex3(&c->a, &c->b);
    bool orig = baseline(&c->a, &c->b);
    bool got = twd_engine_key_less_lex3(&c->a, &c->b);
    bool mut = mutant_unsigned_key(&c->a, &c->b);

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
    static const struct key_case cases[] = {
        {"key_less_signed",          {-5, 0, 0, 0},                    {3, 0, 0, 0}},
        {"key_greater_signed",       {3, 0, 0, 0},                     {-5, 0, 0, 0}},
        {"key_equal_lo_less",        {7, 0, 1, 0},                     {7, 0, 2, 0}},
        {"key_equal_lo_greater",     {7, 0, 2, 0},                     {7, 0, 1, 0}},
        {"key_equal_lo_equal_hi_less", {7, 0, 1, 1},                   {7, 0, 1, 2}},
        {"key_equal_all_equal",      {7, 0, 1, 1},                     {7, 0, 1, 1}},
        {"key_equal_hi_greater",     {7, 0, 1, 2},                     {7, 0, 1, 1}},
        {"key_neg_vs_pos",           {-1, 0, 0, 0},                    {1, 0, 0, 0}},
        {"key_pos_vs_neg",           {1, 0, 0, 0},                     {-1, 0, 0, 0}},
        {"lo_high_bit_less",         {0, 0, 1, 0},                     {0, 0, 0x8000000000000000ull, 0}},
        {"lo_high_bit_greater",      {0, 0, 0x8000000000000000ull, 0}, {0, 0, 1, 0}},
        {"hi_high_bit_less",         {0, 0, 0, 0},                     {0, 0, 0, 0x8000000000000000ull}},
        {"hi_high_bit_greater",      {0, 0, 0, 0x8000000000000000ull}, {0, 0, 0, 1}},
        {"key_min_vs_zero",          {INT32_MIN, 0, 0, 0},             {0, 0, 0, 0}},
        {"key_max_vs_min",           {INT32_MAX, 0, 0, 0},             {INT32_MIN, 0, 0, 0}},
        {"key_decides_before_lo",    {1, 0, 0, 0},                     {2, 0, 0xffffffffffffffffull, 0}},
        {"lo_decides_before_hi",     {5, 0, 5, 0},                     {5, 0, 4, 0xffffffffffffffffull}},
        {"equal_key_lo_zero_equal",  {0, 0, 0, 0},                     {0, 0, 0, 0}},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    key_less_fn_t baseline = ref_key_less_lex3;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (key_less_fn_t)exec_mem;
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
