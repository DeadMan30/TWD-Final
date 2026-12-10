/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef uint32_t *(*xorshift_init_fn_t)(uint32_t *state);

enum {
    GUARD_WORDS = 2,
    STATE_WORDS = 4,
    STORE_WORDS = GUARD_WORDS * 2 + STATE_WORDS
};

struct init_case {
    const char *label;
    uint32_t pre[STORE_WORDS];
};

static const uint32_t seed_state[STATE_WORDS] = {
    0x075bcd15u, 0x159a55e5u, 0x1f123bb5u, 0x05491333u,
};

/* Deliberately broken mutant (seed word 2 off by one) to ensure the harness catches bugs. */
static uint32_t *mutant_xorshift128_init_wrong_word(uint32_t *state) {
    state[0] = 0x075bcd15u;
    state[1] = 0x159a55e5u;
    state[2] = 0x1f123bb4u;
    state[3] = 0x05491333u;
    return state;
}

/* Reference implementation independent of twd_engine_xorshift128_init for CI mode. */
static uint32_t *ref_xorshift128_init(uint32_t *state) {
    state[0] = seed_state[0];
    state[1] = seed_state[1];
    state[2] = seed_state[2];
    state[3] = seed_state[3];
    return state;
}

static int guards_match(const uint32_t *store, const uint32_t *pre) {
    return store[0] == pre[0] && store[1] == pre[1] &&
           store[GUARD_WORDS + STATE_WORDS] == pre[GUARD_WORDS + STATE_WORDS] &&
           store[GUARD_WORDS + STATE_WORDS + 1] == pre[GUARD_WORDS + STATE_WORDS + 1];
}

static int state_is_seed(const uint32_t *store) {
    const uint32_t *state = store + GUARD_WORDS;
    for (int i = 0; i < STATE_WORDS; i++) {
        if (state[i] != seed_state[i]) {
            return 0;
        }
    }
    return 1;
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

static int run_case(xorshift_init_fn_t baseline, const struct init_case *c, int *mutant_killed) {
    uint32_t a[STORE_WORDS];
    uint32_t b[STORE_WORDS];
    uint32_t m[STORE_WORDS];
    memcpy(a, c->pre, sizeof(a));
    memcpy(b, c->pre, sizeof(b));
    memcpy(m, c->pre, sizeof(m));

    uint32_t *pa = baseline(a + GUARD_WORDS);
    uint32_t *pb = twd_engine_xorshift128_init(b + GUARD_WORDS);
    uint32_t *pm = mutant_xorshift128_init_wrong_word(m + GUARD_WORDS);

    int ok = 1;
    if (pa != a + GUARD_WORDS || pb != b + GUARD_WORDS) {
        fprintf(stderr, "FAIL case (%s): wrong returned state pointer\n", c->label);
        ok = 0;
    }
    if (!guards_match(a, c->pre) || !guards_match(b, c->pre)) {
        fprintf(stderr, "FAIL case (%s): write escaped the 16-byte state\n", c->label);
        ok = 0;
    }
    if (!state_is_seed(a) || !state_is_seed(b)) {
        fprintf(stderr, "FAIL case (%s): seed words differ\n", c->label);
        ok = 0;
    }
    if (memcmp(a, b, sizeof(a)) != 0) {
        fprintf(stderr, "FAIL case (%s): replacement/state mismatch\n", c->label);
        ok = 0;
    }
    if (memcmp(a, m, sizeof(a)) != 0 || pm != m + GUARD_WORDS) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct init_case cases[] = {
        {"all_zero", {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
                      0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u}},
        {"all_ones", {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu,
                      0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu}},
        {"alternating", {0xaaaaaaaa, 0x55555555u, 0xaaaaaaaa, 0x55555555u,
                         0xaaaaaaaa, 0x55555555u, 0xaaaaaaaa, 0x55555555u}},
        {"already_seeded", {0xdeadbeefu, 0xcafebabeu, 0x075bcd15u, 0x159a55e5u,
                            0x1f123bb5u, 0x05491333u, 0x11111111u, 0x22222222u}},
        {"seed_one_bit_off", {0xffffffffu, 0x80000000u, 0x075bcd14u, 0x959a55e5u,
                              0x1f023bb5u, 0x05491332u, 0x00000001u, 0x7fffffffu}},
        {"sign_bits", {0x80000000u, 0x7fffffffu, 0x80000000u, 0x7fffffffu,
                       0x80000000u, 0x7fffffffu, 0x80000000u, 0x7fffffffu}},
        {"mixed_bytes", {0x01234567u, 0x89abcdefu, 0xfedcba98u, 0x76543210u,
                         0x00ff00ffu, 0xff00ff00u, 0x0f0f0f0fu, 0xf0f0f0f0u}},
        {"pointer_like", {0x00007fffu, 0xffff0000u, 0x40001000u, 0x00000001u,
                          0x40000000u, 0x00000001u, 0xffffffffu, 0xffffffffu}},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    xorshift_init_fn_t baseline = ref_xorshift128_init;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (xorshift_init_fn_t)exec_mem;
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
