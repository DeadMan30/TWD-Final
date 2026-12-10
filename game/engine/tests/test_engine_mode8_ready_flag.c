/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef struct test_state {
    uint8_t _pad0[0xf8];
    uint32_t flags;
    uint8_t _pad1[4];
} test_state_t;

typedef struct test_owner {
    uint8_t _pad0[8];
    test_state_t *state;
} test_owner_t;

typedef struct test_object {
    uint8_t _pad0[0x80];
    test_owner_t *owner;
    uint8_t _pad1[8];
    int32_t mode;
} test_object_t;

typedef bool (*ready_fn_t)(const void *object);

struct ready_case {
    const char *label;
    int32_t mode;
    int has_owner;
    int has_state;
    uint32_t flags;
    bool expected;
};

/* Reference implementation written independently of the replacement. */
static bool ref_mode8_ready_flag(const void *object) {
    const test_object_t *obj = (const test_object_t *)object;
    if (obj->mode != 8) {
        return false;
    }
    const test_owner_t *owner = obj->owner;
    if (owner == 0) {
        return false;
    }
    const test_state_t *state = owner->state;
    if (state == 0) {
        return false;
    }
    uint32_t flags = state->flags;
    if ((flags & 6u) != 0u) {
        return false;
    }
    uint8_t shifted = (uint8_t)(flags >> 6);
    if ((shifted & 1u) != 0u) {
        return true;
    }
    return false;
}

/* Deliberately broken mutant: ignores the busy bits 1 and 2. */
static bool mutant_ignore_busy_bits(const void *object) {
    const test_object_t *obj = (const test_object_t *)object;
    if (obj->mode != 8) {
        return false;
    }
    const test_owner_t *owner = obj->owner;
    if (owner == 0) {
        return false;
    }
    const test_state_t *state = owner->state;
    if (state == 0) {
        return false;
    }
    return (state->flags & 0x40u) != 0u;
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

static void build_fixture(const struct ready_case *c, test_state_t *state, test_owner_t *owner,
                          test_object_t *object) {
    memset(state, 0xa5, sizeof(*state));
    memset(owner, 0xa5, sizeof(*owner));
    memset(object, 0xa5, sizeof(*object));

    state->flags = c->flags;
    owner->state = c->has_state ? state : 0;
    object->owner = c->has_owner ? owner : 0;
    object->mode = c->mode;
}

static int run_case(ready_fn_t baseline, const struct ready_case *c, int *mutant_killed) {
    test_state_t state;
    test_owner_t owner;
    test_object_t object;
    build_fixture(c, &state, &owner, &object);

    uint8_t snapshot[sizeof(object)];
    memcpy(snapshot, &object, sizeof(snapshot));

    bool want = ref_mode8_ready_flag(&object);
    bool orig = baseline(&object);
    bool got = twd_engine_mode8_ready_flag(&object);
    bool mut = mutant_ignore_busy_bits(&object);

    int ok = 1;
    if (want != c->expected) {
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
    if (memcmp(snapshot, &object, sizeof(snapshot)) != 0) {
        fprintf(stderr, "FAIL case (%s): object buffer was modified\n", c->label);
        ok = 0;
    }
    if (mut != got) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct ready_case cases[] = {
        {"mode8_bit6",              8, 1, 1, 0x00000040u, true},
        {"mode8_bit6_bit7",         8, 1, 1, 0x000000c0u, true},
        {"mode8_bit0_bit6",         8, 1, 1, 0x00000041u, true},
        {"mode8_bit1_bit6",         8, 1, 1, 0x00000042u, false},
        {"mode8_bit2_bit6",         8, 1, 1, 0x00000044u, false},
        {"mode8_bits1_2_bit6",      8, 1, 1, 0x00000046u, false},
        {"mode8_bit5",              8, 1, 1, 0x00000020u, false},
        {"mode8_zero",              8, 1, 1, 0x00000000u, false},
        {"mode8_all_bits",          8, 1, 1, 0xffffffffu, false},
        {"mode8_high_bit6",         8, 1, 1, 0x80000040u, true},
        {"mode7_bit6",              7, 1, 1, 0x00000040u, false},
        {"mode9_bit6",              9, 1, 1, 0x00000040u, false},
        {"mode_negative_bit6",     -8, 1, 1, 0x00000040u, false},
        {"mode8_no_owner",          8, 0, 0, 0x00000040u, false},
        {"mode8_no_state",          8, 1, 0, 0x00000040u, false},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    ready_fn_t baseline = ref_mode8_ready_flag;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (ready_fn_t)exec_mem;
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
