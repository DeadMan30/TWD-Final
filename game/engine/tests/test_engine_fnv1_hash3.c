/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef uint32_t (*hash_fn_t)(const uint32_t *data, uint32_t count);

enum {
    GUARD_WORDS = 4,
    MAX_TRIPLES = 8,
    DATA_WORDS = MAX_TRIPLES * 3,
    STORE_WORDS = GUARD_WORDS * 2 + DATA_WORDS
};

struct hash_case {
    const char *label;
    uint32_t count;
    const uint32_t *words;
    int null_data;
};

static const uint32_t words_one_zero[3] = {
    0x00000000u, 0x00000000u, 0x00000000u,
};

static const uint32_t words_one_ones[3] = {
    0xffffffffu, 0xffffffffu, 0xffffffffu,
};

static const uint32_t words_one_sequential[3] = {
    0x00000001u, 0x00000002u, 0x00000003u,
};

static const uint32_t words_one_high_bits[3] = {
    0x80000000u, 0x7fffffffu, 0xdeadbeefu,
};

static const uint32_t words_two_overflow[6] = {
    0xffffffffu, 0x00000001u, 0x01000193u,
    0x811c9dc5u, 0x80000000u, 0x7fffffffu,
};

static const uint32_t words_three_pattern[9] = {
    0x01234567u, 0x89abcdefu, 0xfedcba98u,
    0x00ff00ffu, 0xff00ff00u, 0x0f0f0f0fu,
    0xf0f0f0f0u, 0xaaaaaaaau, 0x55555555u,
};

static const uint32_t words_five_mixed[15] = {
    0x00000000u, 0x00000001u, 0x00000002u,
    0x7fffffffu, 0x80000000u, 0xffffffffu,
    0x12345678u, 0x9abcdef0u, 0x0badf00du,
    0xfeedfaceu, 0xcafebabeu, 0xdeadbeefu,
    0x01000193u, 0x811c9dc5u, 0xffff0000u,
};

static const uint32_t words_eight_full[24] = {
    0x00000000u, 0xffffffffu, 0xaaaaaaaau,
    0x55555555u, 0x80000000u, 0x7fffffffu,
    0x00000001u, 0x00000002u, 0x00000003u,
    0x01000193u, 0x811c9dc5u, 0xffff0000u,
    0x12345678u, 0x9abcdef0u, 0x0badf00du,
    0xfedcba98u, 0x76543210u, 0x00ff00ffu,
    0xff00ff00u, 0x0f0f0f0fu, 0xf0f0f0f0u,
    0xdeadbeefu, 0xcafebabeu, 0xfeedfaceu,
};

/* Reference FNV-1 implementation, structured independently of the replacement. */
static uint32_t ref_fnv1_hash3(const uint32_t *data, uint32_t count) {
    uint32_t hash = 0x811c9dc5u;
    for (uint32_t record = 0; record < count; record++) {
        for (uint32_t word = 0; word < 3u; word++) {
            hash *= 0x01000193u;
            hash ^= data[record * 3u + word];
        }
    }
    return hash;
}

/*
 * Deliberately broken mutant: FNV-1a word ordering (xor before multiply).
 * It only happens to agree with FNV-1 when every input word is zero.
 */
static uint32_t mutant_fnv1a_hash3(const uint32_t *data, uint32_t count) {
    uint32_t hash = 0x811c9dc5u;
    for (uint32_t i = 0; i < count; i++) {
        hash = (hash ^ data[0]) * 0x01000193u;
        hash = (hash ^ data[1]) * 0x01000193u;
        hash = (hash ^ data[2]) * 0x01000193u;
        data += 3;
    }
    return hash;
}

static void fill_store(uint32_t *store, const struct hash_case *c) {
    for (uint32_t i = 0; i < STORE_WORDS; i++) {
        store[i] = 0xa5a5a5a5u ^ (i * 0x01010101u);
    }
    if (c->words != NULL) {
        for (uint32_t i = 0; i < c->count * 3u; i++) {
            store[GUARD_WORDS + i] = c->words[i];
        }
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

static int run_case(hash_fn_t baseline, const struct hash_case *c, int *mutant_killed) {
    uint32_t a[STORE_WORDS];
    uint32_t b[STORE_WORDS];
    uint32_t m[STORE_WORDS];
    uint32_t pre[STORE_WORDS];

    fill_store(a, c);
    fill_store(b, c);
    fill_store(m, c);
    memcpy(pre, a, sizeof(pre));

    const uint32_t *pa = c->null_data ? NULL : a + GUARD_WORDS;
    const uint32_t *pb = c->null_data ? NULL : b + GUARD_WORDS;
    const uint32_t *pm = c->null_data ? NULL : m + GUARD_WORDS;

    uint32_t want = ref_fnv1_hash3(pa, c->count);
    uint32_t orig = baseline(pa, c->count);
    uint32_t got = twd_engine_fnv1_hash3(pb, c->count);
    uint32_t mut = mutant_fnv1a_hash3(pm, c->count);

    int ok = 1;
    if (memcmp(a, pre, sizeof(a)) != 0 ||
        memcmp(b, pre, sizeof(b)) != 0 ||
        memcmp(m, pre, sizeof(m)) != 0) {
        fprintf(stderr, "FAIL case (%s): function modified guarded input buffer\n", c->label);
        ok = 0;
    }
    if (want != orig) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch (%08x != %08x)\n",
                c->label, want, orig);
        ok = 0;
    }
    if (want != got) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch (%08x != %08x)\n",
                c->label, want, got);
        ok = 0;
    }
    if (mut != got) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct hash_case cases[] = {
        {"zero_count_null",    0u, NULL,                1},
        {"zero_count_buffer",  0u, NULL,                0},
        {"one_all_zero",       1u, words_one_zero,      0},
        {"one_all_ones",       1u, words_one_ones,      0},
        {"one_sequential",     1u, words_one_sequential, 0},
        {"one_high_bits",      1u, words_one_high_bits, 0},
        {"two_overflow",       2u, words_two_overflow,  0},
        {"three_pattern",      3u, words_three_pattern, 0},
        {"five_mixed",         5u, words_five_mixed,    0},
        {"eight_full",         8u, words_eight_full,    0},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    hash_fn_t baseline = ref_fnv1_hash3;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (hash_fn_t)exec_mem;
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
