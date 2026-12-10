/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x1405eb080 (59 bytes, 21 callers)
 *
 * FNV-1 32-bit hash over count 3-word (12-byte) records. Each of the three
 * dwords per record is folded as hash = (hash * FNV_prime) ^ word, so the
 * function consumes exactly count * 12 input bytes. count == 0 returns the
 * FNV offset basis without touching the input pointer. The original machine
 * code keeps the 32-bit counter zero-extended in rdx and processes one record
 * per iteration.
 */
TWD_EXPORT
uint32_t twd_engine_fnv1_hash3(const uint32_t *data, uint32_t count) {
    uint32_t hash = 0x811c9dc5u;
    for (uint32_t i = 0; i < count; i++) {
        hash = (hash * 0x01000193u) ^ data[0];
        hash = (hash * 0x01000193u) ^ data[1];
        hash = (hash * 0x01000193u) ^ data[2];
        data += 3;
    }
    return hash;
}
