/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x1404b48c0 (22 bytes, 9 callers)
 *
 * Stores a byte-valued state field at offset 0x93. When the value actually
 * changes, the dirty byte at offset 0x1c3 is raised so caches can refresh.
 */
TWD_EXPORT
void twd_engine_object_set_state_byte(void *object, uint8_t value) {
    uint8_t *obj = (uint8_t *)object;

    if (obj[0x93] != value) {
        obj[0x93] = value;
        obj[0x1c3] = 1;
    }
}

/*
 * Original: WalkingDead4.exe @ 0x14059c850 (22 bytes, 1 caller)
 *
 * Sets or clears a caller-supplied mask in the 32-bit flag word at offset
 * 0x40 of the object.
 */
TWD_EXPORT
void twd_engine_object_update_flag_mask(void *object, uint32_t mask, bool set) {
    uint32_t *flags = (uint32_t *)((uint8_t *)object + 0x40);

    if (set) {
        *flags |= mask;
    } else {
        *flags &= ~mask;
    }
}

/*
 * Original: WalkingDead4.exe @ 0x1404c7e70 (53 bytes, 3 callers)
 *
 * Reports whether an object in mode 8 has a live owner chain whose flag word
 * has bits 1 and 2 clear while bit 6 is set.
 */
TWD_EXPORT
bool twd_engine_mode8_ready_flag(const void *object) {
    const uint8_t *obj = (const uint8_t *)object;

    if (*(const int32_t *)(obj + 0x90) != 8) return false;
    const uint8_t *owner = *(const uint8_t *const *)(obj + 0x80);
    if (owner == 0) return false;
    const uint8_t *state = *(const uint8_t *const *)(owner + 8);
    if (state == 0) return false;
    uint32_t flags = *(const uint32_t *)(state + 0xf8);
    if ((flags & 6u) != 0u) return false;
    uint8_t shifted = (uint8_t)(flags >> 6);
    if ((shifted & 1u) != 0u) return true;
    return false;
}
