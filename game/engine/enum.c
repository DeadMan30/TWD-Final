/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x1403e0c10 (49 bytes, 6 callers)
 *
 * Normalizes a small enum: values 0 through 4 are returned unchanged and any
 * other value (including negatives) maps to 3. Callers use the result as an
 * index or bit position.
 */
TWD_EXPORT
int32_t twd_engine_enum_identity_default3(int32_t value) {
    switch (value) {
    case 0: return 0;
    case 1: return 1;
    case 2: return 2;
    case 3: return 3;
    case 4: return 4;
    default: return 3;
    }
}

/*
 * Original: WalkingDead4.exe @ 0x1405f4df0 (39 bytes, 1 caller)
 *
 * Small dense enum map: 0 maps to 0, 4 maps to 2, and every other value
 * (including 1..3 and out-of-range inputs) maps to the default of 1.
 */
TWD_EXPORT
int32_t twd_engine_enum_map_default1(int32_t value) {
    switch (value) {
    case 0: return 0;
    case 1: return 1;
    case 2: return 1;
    case 3: return 1;
    case 4: return 2;
    default: return 1;
    }
}

/*
 * Original: WalkingDead4.exe @ 0x140542280 (49 bytes, 1 caller)
 *
 * Branch-chain remap for enum values 3, 4, and 5. Values -1 and 0 map to 1,
 * 3 maps to 2, 4 maps to 10, 5 maps to itself plus 3, and everything else
 * passes through unchanged.
 */
TWD_EXPORT
int32_t twd_engine_enum_remap_3_4_5(int32_t value) {
    switch (value) {
    case -1:
    case 0: return 1;
    case 3: return 2;
    case 4: return 10;
    case 5: return value + 3;
    default: return value;
    }
}
