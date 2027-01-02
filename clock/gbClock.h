/*
 * GenBridge Clock - what the sound device and its test agree on.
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

#ifndef GB_CLOCK_H
#define GB_CLOCK_H

// The UIDs are what programs save: never change them
#define GB_CLOCK_NAME           "GenBridge Clock"
#define GB_CLOCK_UID            "GenBridgeClock"
#define GB_CLOCK_RETURN_NAME    "GenBridge Clock Return"
#define GB_CLOCK_RETURN_UID     "GenBridgeClockReturn"

#define GB_CLOCK_CHANNELS       (8)      // the most
#define GB_CLOCK_USUAL          (2)      // until the 8-channel format is chosen. Notes §5

#endif // GB_CLOCK_H
