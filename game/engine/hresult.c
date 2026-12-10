/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x1404d50d0 (16 bytes, 5 callers)
 *
 * Converts a Win32 error code into an HRESULT. Positive codes are given the
 * FACILITY_WIN32 prefix and keep only their low 16 bits; zero and negative
 * values are already HRESULT-compatible and pass through unchanged.
 */
TWD_EXPORT
int32_t twd_engine_hresult_from_win32(int32_t code) {
    if (code <= 0) {
        return code;
    }
    return (int32_t)((code & 0xffff) | 0x80070000);
}
