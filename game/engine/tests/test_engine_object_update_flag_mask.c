/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef void (*update_mask_fn_t)(void *object, uint32_t mask, bool set);

#define OBJ_SIZE  0x100u
#define FLAGS_OFF 0x40u

struct mask_case {
    const char *label;
    uint32_t initial_flags;
    uint32_t mask;
    bool set;
    uint8_t fill;
};

static uint32_t get_flags(const uint8_t *obj) {
    uint32_t value;

    memcpy(&value, obj + FLAGS_OFF, sizeof(value));
    return value;
}

static void put_flags(uint8_t *obj, uint32_t value) {
    memcpy(obj + FLAGS_OFF, &value, sizeof(value));
}

/* Reference implementation written independently of the replacement. */
static void ref_object_update_flag_mask(void *object, uint32_t mask, bool set) {
    uint8_t *obj = (uint8_t *)object;
    uint32_t flags = get_flags(obj);

    if (set) {
        flags |= mask;
    } else {
        flags &= ~mask;
    }
    put_flags(obj, flags);
}

/* Deliberately broken mutant: always sets the mask bits and ignores clear. */
static void mutant_always_set(void *object, uint32_t mask, bool set) {
    uint8_t *obj = (uint8_t *)object;
    uint32_t flags = get_flags(obj);

    (void)set;
    flags |= mask;
    put_flags(obj, flags);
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

static void init_object(uint8_t *obj, const struct mask_case *c) {
    memset(obj, c->fill, OBJ_SIZE);
    put_flags(obj, c->initial_flags);
}

static int run_case(update_mask_fn_t baseline, const struct mask_case *c,
                    int *mutant_killed) {
    _Alignas(16) uint8_t want[OBJ_SIZE];
    _Alignas(16) uint8_t orig[OBJ_SIZE];
    _Alignas(16) uint8_t got[OBJ_SIZE];
    _Alignas(16) uint8_t mut[OBJ_SIZE];

    init_object(want, c);
    init_object(orig, c);
    init_object(got, c);
    init_object(mut, c);

    ref_object_update_flag_mask(want, c->mask, c->set);
    baseline(orig, c->mask, c->set);
    twd_engine_object_update_flag_mask(got, c->mask, c->set);
    mutant_always_set(mut, c->mask, c->set);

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
    static const struct mask_case cases[] = {
        {"set_bit0",              0x00000000u, 0x00000001u, true,  0x00u},
        {"clear_bit0",            0xffffffffu, 0x00000001u, false, 0x00u},
        {"set_mixed",             0x12345678u, 0x0f0f0f0fu, true,  0xa5u},
        {"clear_mixed",           0x12345678u, 0x0f0f0f0fu, false, 0xa5u},
        {"set_zero_mask",         0xdeadbeefu, 0x00000000u, true,  0x33u},
        {"clear_zero_mask",       0xdeadbeefu, 0x00000000u, false, 0x33u},
        {"set_all",               0x00000001u, 0xffffffffu, true,  0x5au},
        {"clear_all",             0xffffffffu, 0xffffffffu, false, 0x5au},
        {"set_already_set",       0x0000000fu, 0x0000000fu, true,  0x5au},
        {"clear_already_clear",   0xfffffff0u, 0x0000000fu, false, 0x5au},
        {"set_high_bit",          0x7fffffffu, 0x80000000u, true,  0x00u},
        {"clear_high_bit",        0x80000001u, 0x80000000u, false, 0x00u},
        {"set_preserves_canary",  0x00000000u, 0x00000002u, true,  0xc3u},
        {"clear_preserves_canary", 0x000000ffu, 0x00000080u, false, 0xc3u},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    update_mask_fn_t baseline = ref_object_update_flag_mask;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (update_mask_fn_t)exec_mem;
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
