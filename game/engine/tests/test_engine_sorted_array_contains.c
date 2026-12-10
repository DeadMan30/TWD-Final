/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef twd_engine_sorted_array_t test_sorted_array_t;

typedef bool (*contains_fn_t)(const test_sorted_array_t *array, uint64_t key);

struct search_case {
    const char *label;
    const uint64_t *items;
    int32_t count;
    uint64_t key;
    uint64_t expected;
};

/* Reference implementation written independently of the replacement. */
static bool ref_sorted_array_contains(const test_sorted_array_t *array, uint64_t key) {
    int64_t count = array->count;
    const uint64_t *first = array->items;
    const uint64_t *last = first + count;
    while (count > 0) {
        int64_t half = count >> 1;
        const uint64_t *mid = first + half;
        if (*mid < key) {
            first = mid + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    if (first == last) {
        return false;
    }
    return *first == key;
}

/* Deliberately broken mutant: skips the final equality check. */
static bool mutant_skip_equality(const test_sorted_array_t *array, uint64_t key) {
    int64_t count = array->count;
    const uint64_t *first = array->items;
    const uint64_t *last = first + count;
    while (count > 0) {
        int64_t half = count >> 1;
        const uint64_t *mid = first + half;
        if (*mid < key) {
            first = mid + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    return first != last;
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

static int run_case(contains_fn_t baseline, const struct search_case *c, int *mutant_killed) {
    uint64_t work[32];
    uint64_t before[32];
    test_sorted_array_t array;

    if (c->count > (int32_t)(sizeof(work) / sizeof(work[0]))) {
        fprintf(stderr, "FAIL case (%s): test array too large\n", c->label);
        return 0;
    }
    memset(work, 0xa5, sizeof(work));
    if (c->count > 0) {
        memcpy(work, c->items, (size_t)c->count * sizeof(work[0]));
    }
    memcpy(before, work, sizeof(work));

    memset(&array, 0, sizeof(array));
    array.count = c->count;
    array.items = work;

    bool want = ref_sorted_array_contains(&array, c->key);
    bool orig = baseline(&array, c->key);
    bool got = twd_engine_sorted_array_contains(&array, c->key);
    bool mut = mutant_skip_equality(&array, c->key);

    int ok = 1;
    if ((uint64_t)want != c->expected) {
        fprintf(stderr, "FAIL case (%s): reference mismatch (%d != %d)\n",
                c->label, (int)want, (int)c->expected);
        ok = 0;
    }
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
    if (memcmp(before, work, sizeof(work)) != 0) {
        fprintf(stderr, "FAIL case (%s): array contents were modified\n", c->label);
        ok = 0;
    }
    if (mut != got) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const uint64_t dummy[1] = {0};
    static const uint64_t single[1] = {7};
    static const uint64_t pair[2] = {2, 9};
    static const uint64_t odd[5] = {1, 3, 5, 7, 9};
    static const uint64_t even[6] = {2, 4, 6, 8, 10, 12};
    static const uint64_t dup[5] = {4, 4, 4, 4, 4};
    static const uint64_t big[17] = {
        0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150, 160
    };
    static const uint64_t high[2] = {0x8000000000000000ull, 0xffffffffffffffffull};

    static const struct search_case cases[] = {
        {"empty_zero",              dummy,  0, 0,                          false},
        {"empty_five",              dummy,  0, 5,                          false},
        {"single_hit",              single, 1, 7,                          true},
        {"single_low",              single, 1, 6,                          false},
        {"single_high",             single, 1, 8,                          false},
        {"pair_first",              pair,   2, 2,                          true},
        {"pair_last",               pair,   2, 9,                          true},
        {"pair_below",              pair,   2, 1,                          false},
        {"pair_between",            pair,   2, 5,                          false},
        {"pair_above",              pair,   2, 10,                         false},
        {"odd_first",               odd,    5, 1,                          true},
        {"odd_middle",              odd,    5, 5,                          true},
        {"odd_last",                odd,    5, 9,                          true},
        {"odd_below",               odd,    5, 0,                          false},
        {"odd_above",               odd,    5, 10,                         false},
        {"odd_gap_two",             odd,    5, 2,                          false},
        {"odd_gap_four",            odd,    5, 4,                          false},
        {"odd_gap_six",             odd,    5, 6,                          false},
        {"odd_gap_eight",           odd,    5, 8,                          false},
        {"even_first",              even,   6, 2,                          true},
        {"even_middle",             even,   6, 6,                          true},
        {"even_last",               even,   6, 12,                         true},
        {"even_below",              even,   6, 1,                          false},
        {"even_above",              even,   6, 13,                         false},
        {"even_gap",                even,   6, 7,                          false},
        {"dup_hit",                 dup,    5, 4,                          true},
        {"dup_below",               dup,    5, 3,                          false},
        {"dup_above",               dup,    5, 5,                          false},
        {"big_first",               big,   17, 0,                          true},
        {"big_middle",              big,   17, 80,                         true},
        {"big_last",                big,   17, 160,                        true},
        {"big_below",               big,   17, 5,                          false},
        {"big_gap",                 big,   17, 81,                         false},
        {"big_above",               big,   17, 161,                        false},
        {"high_first",              high,   2, 0x8000000000000000ull,      true},
        {"high_last",               high,   2, 0xffffffffffffffffull,      true},
        {"high_zero",               high,   2, 0,                          false},
        {"high_near_first",         high,   2, 0x8000000000000001ull,      false},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    contains_fn_t baseline = ref_sorted_array_contains;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (contains_fn_t)exec_mem;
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
