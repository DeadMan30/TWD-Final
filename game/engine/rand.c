/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x14034e0a0 (31 bytes)
 *
 * Initializes a 128-bit Marsaglia xorshift state to the engine's fixed seed
 * words and returns the state pointer.
 */
TWD_EXPORT
uint32_t *twd_engine_xorshift128_init(uint32_t state[4]) {
    state[0] = 0x075bcd15u;
    state[1] = 0x159a55e5u;
    state[2] = 0x1f123bb5u;
    state[3] = 0x05491333u;
    return state;
}

/*
 * Original: WalkingDead4.exe @ 0x14034e1e0 (47 bytes, 97 callers)
 *
 * Advances the 4-word (128-bit) Marsaglia xorshift state in place and returns
 * the new state[3] word. MSVC folded (t >> 8) ^ (w >> 19) into
 * ((w >> 11) ^ t) >> 8 in machine code; both expressions are identical for
 * all uint32_t inputs.
 */
TWD_EXPORT
uint32_t twd_engine_xorshift128_next(uint32_t state[4]) {
    uint32_t s0 = state[0];
    uint32_t t = s0 ^ (s0 << 11);
    state[0] = state[1];
    state[1] = state[2];
    uint32_t w = state[3];
    state[2] = w;
    uint32_t tmp = ((w >> 11) ^ t) >> 8;
    w = tmp ^ w ^ t;
    state[3] = w;
    return w;
}
