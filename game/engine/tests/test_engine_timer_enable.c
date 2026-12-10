/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef twd_engine_timer_t test_timer_t;

typedef union timer_buf {
    test_timer_t timer;
    uint8_t bytes[0x100];
} timer_buf_t;

typedef void (*timer_fn_t)(test_timer_t *timer, bool enable);

struct timer_case {
    const char *label;
    float minimum;
    float current;
    uint8_t enabled;
    bool enable;
};

/* Reference implementation written independently of the replacement. */
static void ref_timer_enable(test_timer_t *timer, bool enable) {
    if (enable) {
        float minimum = timer->minimum;
        if (minimum > 0.0f) {
            float current = timer->current;
            if (!(current > 0.0f) && !timer->enabled) {
                float diff = current - minimum;
                if (!(diff >= 0.0f)) {
                    current = minimum;
                }
                timer->current = current;
            }
        }
    }
    timer->enabled = enable;
}

/* Deliberately broken mutant: clamps even when the timer was already enabled. */
static void mutant_ignore_enabled(test_timer_t *timer, bool enable) {
    if (enable) {
        float minimum = timer->minimum;
        if (minimum > 0.0f) {
            float current = timer->current;
            if (!(current > 0.0f)) {
                float diff = current - minimum;
                if (!(diff >= 0.0f)) {
                    current = minimum;
                }
                timer->current = current;
            }
        }
    }
    timer->enabled = enable;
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

static void build_fixture(const struct timer_case *c, timer_buf_t *buf) {
    memset(buf->bytes, 0xa5, sizeof(buf->bytes));
    buf->timer.minimum = c->minimum;
    buf->timer.current = c->current;
    buf->timer.enabled = c->enabled;
}

static int run_case(timer_fn_t baseline, const struct timer_case *c, int *mutant_killed) {
    timer_buf_t want;
    timer_buf_t orig;
    timer_buf_t got;
    timer_buf_t mut;

    build_fixture(c, &want);
    memcpy(&orig, &want, sizeof(want));
    memcpy(&got, &want, sizeof(want));
    memcpy(&mut, &want, sizeof(want));

    ref_timer_enable(&want.timer, c->enable);
    baseline(&orig.timer, c->enable);
    twd_engine_timer_enable(&got.timer, c->enable);
    mutant_ignore_enabled(&mut.timer, c->enable);

    int ok = 1;
    if (memcmp(want.bytes, orig.bytes, sizeof(want.bytes)) != 0) {
        fprintf(stderr, "FAIL case (%s): reference/original mismatch\n", c->label);
        ok = 0;
    }
    if (memcmp(want.bytes, got.bytes, sizeof(want.bytes)) != 0) {
        fprintf(stderr, "FAIL case (%s): replacement mismatch\n", c->label);
        ok = 0;
    }
    if (memcmp(mut.bytes, got.bytes, sizeof(mut.bytes)) != 0) {
        *mutant_killed = 1;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const struct timer_case cases[] = {
        {"clamp_zero",                2.5f,  0.0f,      0, true},
        {"clamp_negative",            1.0f,  -5.0f,     0, true},
        {"clamp_negative_infinity",   1.0f,  -INFINITY, 0, true},
        {"clamp_nan_current",         1.0f,  NAN,       0, true},
        {"positive_untouched",        1.0f,  3.0f,      0, true},
        {"positive_below_min",        5.0f,  0.5f,      0, true},
        {"positive_infinity",         1.0f,  INFINITY,  0, true},
        {"tiny_positive",            1.0f,  1e-30f,    0, true},
        {"equal_min",                 2.5f,  2.5f,      0, true},
        {"already_enabled",           1.0f,  0.0f,      1, true},
        {"disable_untouched",         1.0f,  0.0f,      0, false},
        {"disable_positive",          2.0f,  5.0f,      1, false},
        {"disable_negative",          1.0f,  -3.0f,     0, false},
        {"zero_min",                  0.0f,  -1.0f,     0, true},
        {"negative_min",             -2.0f,  -10.0f,    0, true},
        {"nan_min",                   NAN,   0.0f,      0, true},
    };

    const int total = (int)(sizeof(cases) / sizeof(cases[0]));
    int passed = 0;
    int failed = 0;
    int mutant_killed = 0;
    int live_orig = 0;

    timer_fn_t baseline = ref_timer_enable;
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
    void *exec_mem = NULL;
    if (argc >= 2 && argv[1][0] != '\0') {
        exec_mem = load_exec_code(argv[1]);
        if (!exec_mem) {
            return 2;
        }
        baseline = (timer_fn_t)exec_mem;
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
