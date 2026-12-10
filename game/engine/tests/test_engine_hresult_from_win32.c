/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef int32_t (*hresult_fn_t)(int32_t code);

struct hresult_case {
    const char *label;
    int32_t code;
    uint32_t expected;
};

/* Reference implementation written independently of the replacement. */
static int32_t ref_hresult_from_win32(int32_t code) {
    if (code <= 0) {
        return code;
    }
    return (int32_t)(((uint32_t)code & 0xffffu) | 0x80070000u);
}

/* Deliberately broken mutant: forgets to truncate to the low 16 bits. */
static int32_t mutant_hresult_unmasked(int32_t code) {
    if (code <= 0) {
        return code;
    }
    return (int32_t)((uint32_t)code | 0x80070000u);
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

static int run_case(hresult_fn_t baseline, const struct hresult_case *c, int *mutant_killed) {
    uint32_t want = (uint32_t)ref_hresult_from_win32(c->code);
    uint32_t orig = (uint32_t)baseline(c->code);
    uint32_t got = (uint32_t)twd_engine_hresult_from_win32(c->code);
    uint32_t mut = (uint32_t)mutant_hresult_unmasked(c->code);

    int ok = 1;
    if (want != c->expected) {
        fprintf(stderr, "FAIL case (%s): reference/expected mismatch (%08x != %08x)\n",
                c->label, (unsigned)want, (unsigned)c->expected);
        ok = 0;
    }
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
    static const struct hresult_case cases[] = {
        {"int32_min",        INT32_MIN,      0x80000000u},
        {"negative_1000",    -1000,          0xfffffc18u},
        {"negative_one",     -1,             0xffffffffu},
        {"zero",             0,              0x00000000u},
        {"one",              1,              0x80070001u},
        {"file_not_found",   2,              0x80070002u},
        {"access_denied",    5,              0x80070005u},
        {"low_7f",           0x7f,           0x8007007fu},
        {"low_8000",         0x8000,         0x80078000u},
        {"low_ffff",         0xffff,         0x8007ffffu},
        {"high_10000",       0x10000,        0x80070000u},
        {"mixed_12345678",   0x12345678,     0x80075678u},
        {"int32_max",        INT32_MAX,      0x8007ffffu},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    hresult_fn_t baseline = ref_hresult_from_win32;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (hresult_fn_t)exec_mem;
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
