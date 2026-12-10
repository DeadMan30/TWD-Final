/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x140958900 (40 bytes, 2 callers)
 *
 * Quantizes an unsigned value into a compact exponent/3-bit-mantissa code:
 * values below 8 pass through, values 8..15 keep their low nibble, and larger
 * values are rounded-halved until they fit below 16 while eight is added to
 * the result for every halving. The original callers pack the result into
 * float exponent fields.
 */
TWD_EXPORT
uint32_t twd_engine_log2_bucket_u32(uint32_t value) {
    uint32_t level = 0;

    if (value < 8u) {
        return value;
    }
    while (value >= 0x10u) {
        value = (value + 1u) >> 1;
        level++;
    }
    return (8u + level * 8u) | (value - 8u);
}

/*
 * Original: WalkingDead4.exe @ 0x140958930 (21 bytes, 2 callers)
 *
 * Inverse of the packing above: rebuilds a magnitude from an
 * exponent/3-bit-mantissa code. Codes whose exponent field is zero pass
 * through untouched; otherwise the stored mantissa is offset by eight and
 * shifted left by the exponent minus one.
 */
TWD_EXPORT
int32_t twd_engine_log2_bucket_expand_u32(int32_t code) {
    int32_t exp = (code >> 3) & 0x1f;

    if (exp != 0) {
        code = ((code & 7) + 8) << (exp - 1);
    }
    return code;
}

/*
 * Original: WalkingDead4.exe @ 0x14061cab0 (24 bytes, 2 callers)
 *
 * Tests one bit in a packed little-endian array of 32-bit words. The word
 * index is the high bits of the bit index and the bit number is the low five.
 */
TWD_EXPORT
bool twd_engine_bitset_test(const uint32_t *bits, uint32_t index) {
    return (bits[index >> 5] & (1u << (index & 31u))) != 0u;
}
