/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x1402c2540 (37 bytes, 3 callers)
 *
 * Lexicographic strict-less comparator for three-key records: a signed 32-bit
 * key first, then an unsigned 64-bit low key, then an unsigned 64-bit high
 * key. Returns true only when the first differing field compares less.
 */
TWD_EXPORT
bool twd_engine_key_less_lex3(const twd_engine_key3_t *a, const twd_engine_key3_t *b) {
    if (a->key != b->key) return a->key < b->key;
    if (a->lo != b->lo) return a->lo < b->lo;
    uint64_t bh = b->hi;
    uint64_t ah = a->hi;
    if (ah != bh) return bh > ah;
    return false;
}
