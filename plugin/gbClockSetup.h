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
// Notes: Docs/code-notes/gbClockSetup.md - "// notes §k" refers there.

#ifndef __GB_CLOCK_SETUP_H__
#define __GB_CLOCK_SETUP_H__

#include <stdbool.h>
#include <stddef.h>

// Installs and removes GenBridge Clock from the plug-in's own menu: Mac only, elsewhere all of these answer false
bool gb_clock_can_install(void);      // the clock is inside this plug-in
bool gb_clock_installed(void);
bool gb_clock_setup(bool install);    // macOS asks for the password; false: one is under way already
bool gb_clock_busy(void);
bool gb_clock_answer(bool * ok, char * text, size_t len);  // true once, when it has finished

#endif // __GB_CLOCK_SETUP_H__
