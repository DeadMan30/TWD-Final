/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x1405481d0 (20 bytes, 6 callers)
 *
 * Maps the inclusive range 3..8 to 8 and every other input (including
 * negative values, which wrap when the offset is formed) to 2.
 */
TWD_EXPORT
uint32_t twd_engine_range_select_8_2(uint32_t value) {
    return (value - 3u) <= 5u ? 8u : 2u;
}

/*
 * Original: WalkingDead4.exe @ 0x1405edb30 (20 bytes, 3 callers)
 *
 * Two-argument selector: returns 3 when the first argument is nonzero and
 * the second is below 2, and 4 in all other cases.
 */
TWD_EXPORT
int32_t twd_engine_flag_select_3_4(int32_t a, int32_t b) {
    if (b >= 2) {
        return 4;
    }
    if (a != 0) {
        return 3;
    }
    return 4;
}

/*
 * Original: WalkingDead4.exe @ 0x1403f2b20 (19 bytes, 1 caller)
 *
 * True when the flag word contains no bits other than bit 2, or when the
 * tested value is strictly above the limit in an unsigned comparison.
 */
TWD_EXPORT
bool twd_engine_flags_or_above_limit(uint32_t flags, uint32_t limit, uint32_t value) {
    return (flags & ~4u) == 0u || value > limit;
}

/*
 * Original: WalkingDead4.exe @ 0x1405c38f0 (60 bytes, 3 callers)
 *
 * Selector-driven flag test: selectors 1, 2, and 4 test bits 0, 1, and 2 of
 * the 32-bit word at offset 0x18. Every other selector tests a zero mask and
 * therefore returns false while still reading the word.
 */
TWD_EXPORT
bool twd_engine_selector_bit_test(const void *object, int32_t selector) {
    uint32_t mask;
    switch (selector) {
    case 1: mask = 1u; break;
    case 2: mask = 2u; break;
    case 4: mask = 4u; break;
    default: mask = 0u; break;
    }
    return (*(const uint32_t *)((const uint8_t *)object + 0x18) & mask) != 0u;
}
