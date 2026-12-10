/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef int32_t (*enum_fn_t)(int32_t value);

struct enum_case {
    const char *label;
    int32_t value;
};

/* Reference implementation written independently of the replacement. */
static int32_t ref_enum_map_default1(int32_t value) {
    switch (value) {
    case 0:
        return 0;
    case 4:
        return 2;
    default:
        return 1;
    }
}

/* Deliberately broken mutant: also maps the out-of-range value 5 to 2. */
static int32_t mutant_accepts_five(int32_t value) {
    switch (value) {
    case 0:
        return 0;
    case 4:
        return 2;
    case 5:
        return 2;
    default:
        return 1;
    }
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

static int run_case(enum_fn_t baseline, const struct enum_case *c, int *mutant_killed) {
    int32_t want = ref_enum_map_default1(c->value);
    int32_t orig = baseline(c->value);
    int32_t got = twd_engine_enum_map_default1(c->value);
    int32_t mut = mutant_accepts_five(c->value);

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
    static const struct enum_case cases[] = {
        {"int32_min",     INT32_MIN},
        {"negative_1000", -1000},
        {"negative_two",  -2},
        {"negative_one",  -1},
        {"zero",          0},
        {"one",           1},
        {"two",           2},
        {"three",         3},
        {"four",          4},
        {"five",          5},
        {"six",           6},
        {"seven",         7},
        {"eight",         8},
        {"hundred",       100},
        {"int32_max",     INT32_MAX},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    enum_fn_t baseline = ref_enum_map_default1;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (enum_fn_t)exec_mem;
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
