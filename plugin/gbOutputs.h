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
// Notes: Docs/code-notes/gbOutputs.md - "// notes §k" refers there.

#ifndef GB_OUTPUTS_H
#define GB_OUTPUTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "device.h"

#ifdef __cplusplus
extern "C" {
#endif

// The devices to play out of, in order of preference, connected or not - notes §1
#define GB_OUTPUTS_MAX     (8)
#define GB_OUTPUTS_TEXT    (GB_OUTPUTS_MAX * (DEVICE_UID_LEN + DEVICE_NAME_LEN + 8))

typedef struct {
    char uid[DEVICE_UID_LEN];
    char name[DEVICE_NAME_LEN];
} tGbOutput;

typedef struct {
    tGbOutput entry[GB_OUTPUTS_MAX];
    int       count;
} tGbOutputs;

// What a panel shows
typedef struct {
    tGbOutputs list;
    bool       returned;    // a more preferred one is back, and waits for the host to stop
} tGbOutputsView;

// No lock of its own: the bridge keeps one around it
int gb_outputs_find(const tGbOutputs * list, const char * uid);                                                     // -1: not in it
const tDeviceInfo * gb_outputs_device(const tGbOutput * output, const tDeviceInfo * all, uint32_t count);           // notes §2; NULL: not connected
int gb_outputs_best(const tGbOutputs * list, const tDeviceInfo * all, uint32_t count, const tDeviceInfo ** device); // the first connected; -1: none
void gb_outputs_refresh(tGbOutputs * list, const tDeviceInfo * all, uint32_t count);                                // notes §2: today's names and UIDs
void gb_outputs_prefer(tGbOutputs * list, const char * uid, const char * name, const tDeviceInfo * all, uint32_t count);
bool gb_outputs_add(tGbOutputs * list, const char * uid, const char * name);                                        // last; false: there already, or no room
bool gb_outputs_move(tGbOutputs * list, int i, int by);
bool gb_outputs_forget(tGbOutputs * list, int i);

// "uid<tab>name", a line each - notes §3
size_t gb_outputs_write(const tGbOutputs * list, const char * key, char * out, size_t len);
void gb_outputs_read_line(tGbOutputs * list, const char * line, size_t len);

// The list last used on this Mac, where a new GenBridge starts - and, after `uid`, a project from before there was a list
void gb_outputs_load(tGbOutputs * list);
void gb_outputs_start(tGbOutputs * list, const char * uid, const char * name);
void gb_outputs_save(const tGbOutputs * list);

#ifdef __cplusplus
}
#endif

#endif // GB_OUTPUTS_H
