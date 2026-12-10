/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Internal lower-bound walk for a sorted array of 64-bit keys. The counting
 * form mirrors the original inlined algorithm and keeps the code generation
 * stable.
 */
static inline const uint64_t *twd_lower_bound_u64(const uint64_t *first,
                                                  const uint64_t *last,
                                                  uint64_t value) {
    int64_t count = last - first;

    while (count > 0) {
        int64_t half = count >> 1;
        const uint64_t *mid = first + half;

        if (*mid < value) {
            first = mid + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    return first;
}

/*
 * Original: WalkingDead4.exe @ 0x1405efce0 (91 bytes, 1 caller)
 *
 * Binary-searches a count-prefixed sorted array of 64-bit keys and reports
 * whether the key is present. A zero count never matches.
 */
TWD_EXPORT
bool twd_engine_sorted_array_contains(const twd_engine_sorted_array_t *array, uint64_t key) {
    const uint64_t *first = array->items;
    const uint64_t *last = first + array->count;
    const uint64_t *found = twd_lower_bound_u64(first, last, key);

    return found != last && *found == key;
}
