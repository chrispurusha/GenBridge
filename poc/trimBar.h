/*
 * GenBridge - bridge any CoreAudio device into a DAW.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/trim.h.md - "// notes §k" refers there.

#ifndef TRIM_BAR_H
#define TRIM_BAR_H

#include <math.h>
#include <stdbool.h>

#include "trim.h"

#define TRIM_DOUBLE_SECS     (0.4)
#define TRIM_DOUBLE_REACH    (6.0)

// notes §2 - the bar under the pointer, for a press and the drag after it
typedef struct {
    bool   held;
    int    bar;
    double left, width;
    double pressedAt, x;      // the last press that could begin a double click
} tTrimBar;

static inline double trim_bar_at(const tTrimBar * b, double x) {
    double v = (x - b->left) / b->width;

    return (v < 0.0) ? 0.0 : ((v > 1.0) ? 1.0 : v);
}

// What a press sets the trim to: where it is, or 0 dB for the second of a double click, which no drag then moves
static inline double trim_bar_press(tTrimBar * b, int bar, double left, double width, double x, double now) {
    bool twice = (bar == b->bar) && ((now - b->pressedAt) < TRIM_DOUBLE_SECS) && (fabs(x - b->x) < TRIM_DOUBLE_REACH);

    *b = (tTrimBar){
        !twice, bar, left, width, twice ? -TRIM_DOUBLE_SECS : now, x
    };
    return twice ? trim_unity() : trim_bar_at(b, x);
}

#endif // TRIM_BAR_H
