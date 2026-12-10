/* SPDX-License-Identifier: GPL-2.0-only */
#include "twd_game.h"

/*
 * Original: WalkingDead4.exe @ 0x14054b2a0 (57 bytes, 2 callers)
 *
 * Enables a timer. While enabling, if the minimum is positive, the timer was
 * not already enabled, and the current value is non-positive, the current
 * value is raised to the minimum when it lies below it. The enable flag is
 * stored on every path.
 */
TWD_EXPORT
void twd_engine_timer_enable(twd_engine_timer_t *timer, bool enable) {
    if (enable) {
        float minimum = timer->minimum;

        if (minimum > 0.0f) {
            float current = timer->current;

            if (!(current > 0.0f)) {
                if (!timer->enabled) {
                    float diff = current - minimum;

                    if (!(diff >= 0.0f)) {
                        current = minimum;
                    }
                    timer->current = current;
                }
            }
        }
    }
    timer->enabled = enable;
}
