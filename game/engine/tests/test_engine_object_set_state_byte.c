/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef void (*set_state_fn_t)(void *object, uint8_t value);

#define OBJ_SIZE  0x200u
#define STATE_OFF 0x93u
#define DIRTY_OFF 0x1c3u

struct state_case {
    const char *label;
    uint8_t initial_state;
    uint8_t initial_dirty;
    uint8_t value;
    uint8_t fill;
};

/* Reference implementation written independently of the replacement. */
static void ref_object_set_state_byte(void *object, uint8_t value) {
    uint8_t *obj = (uint8_t *)object;

    if (obj[STATE_OFF] != value) {
        obj[STATE_OFF] = value;
        obj[DIRTY_OFF] = 1;
    }
}

/* Deliberately broken mutant: marks the object dirty even when unchanged. */
static void mutant_always_dirty(void *object, uint8_t value) {
    uint8_t *obj = (uint8_t *)object;

    obj[STATE_OFF] = value;
    obj[DIRTY_OFF] = 1;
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

static void init_object(uint8_t *obj, const struct state_case *c) {
    memset(obj, c->fill, OBJ_SIZE);
    obj[STATE_OFF] = c->initial_state;
    obj[DIRTY_OFF] = c->initial_dirty;
}

static int run_case(set_state_fn_t baseline, const struct state_case *c, int *mutant_killed) {
    uint8_t want[OBJ_SIZE];
    uint8_t orig[OBJ_SIZE];
    uint8_t got[OBJ_SIZE];
    uint8_t mut[OBJ_SIZE];

    init_object(want, c);
    init_object(orig, c);
    init_object(got, c);
    init_object(mut, c);

    ref_object_set_state_byte(want, c->value);
    baseline(orig, c->value);
    twd_engine_object_set_state_byte(got, c->value);
    mutant_always_dirty(mut, c->value);

    int ok = 1;
    if (memcmp(orig, want, sizeof(want)) != 0) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch\n", c->label);
        ok = 0;
    }
    if (memcmp(got, want, sizeof(want)) != 0) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch\n", c->label);
        ok = 0;
    }
    if (memcmp(mut, want, sizeof(want)) != 0) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct state_case cases[] = {
        {"changed_zero_to_five",       0x00u, 0x00u, 0x05u, 0xa5u},
        {"equal_preserves_dirty",      0x07u, 0x5au, 0x07u, 0xa5u},
        {"changed_ff_to_zero",         0xffu, 0x00u, 0x00u, 0xa5u},
        {"changed_zero_to_ff",         0x00u, 0x7eu, 0xffu, 0xa5u},
        {"equal_dirty_already_one",    0x11u, 0x01u, 0x11u, 0x00u},
        {"equal_zero_preserves_zero",  0x00u, 0x00u, 0x00u, 0xffu},
        {"changed_one_to_zero",        0x01u, 0x00u, 0x00u, 0x5au},
        {"changed_zero_to_one",        0x00u, 0x00u, 0x01u, 0x5au},
        {"changed_max_to_mid",         0xffu, 0x03u, 0x80u, 0xa5u},
        {"changed_mid_to_max",         0x80u, 0x00u, 0xffu, 0xa5u},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    set_state_fn_t baseline = ref_object_set_state_byte;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (set_state_fn_t)exec_mem;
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
