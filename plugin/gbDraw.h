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
// Notes: Docs/code-notes/gbDraw.h.md - "// notes §k" refers there.

#ifndef GB_DRAW_H
#define GB_DRAW_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

#include "device.h"
#include "gbAlign.h"
#include "gbOutputs.h"
#include "gbParams.h"

// The editor's contents, drawn through SynthLib's renderer - the same render_rectangle(),
// render_text() and draw_button() the sibling applications use, so this cannot drift away from
// their look without the change being visible in all of them.

// notes §1
#define GB_PANEL_W       (520.0) // the controls
#define GB_CANVAS_W      (666.0)          // and Trim and the meter beside them: notes §34
#define GB_MENU_BAR_H    (20.0)   // the in-window menu bar, as the AllAlike plug-ins have
#define GB_CANVAS_H      (572.0)

// A click landed on a control that the HOST must be told about, because these are VST3 parameters
// and changing one behind the host's back would leave its automation and its saved state wrong.
typedef enum {
    eGbEditNone = 0,
    eGbEditDevice,
    eGbEditRate,
    eGbEditFrames,
    eGbEditTrim,
    eGbEditMode,
    eGbEditFirstChannel,
    eGbEditMidiDest,
    eGbEditMeasure,
    eGbEditOffset,
    eGbEditMidiChannel,
    eGbEditTestNote,
    eGbEditSource,        // an audio device, or the host's own input - the External Instrument mode
    eGbEditRole,          // the effect: capture a device, or align a recording (params notes §6)
    eGbEditExtraLatency,
    eGbEditPassOn,        // playing out: the host keeps the sound too (params notes §9)
    eGbEditRealign,       // a button, not a parameter
    eGbEditOutputUp,      // likewise, `normalized` being the place in the list (notes §32)
    eGbEditOutputDown,
    eGbEditOutputForget,
    eGbEditOutputMove,    // dragged `by` places, when it is let go
} tGbEdit;

typedef struct {
    tGbEdit which;
    double  normalized;    // the new value, already normalised for the parameter
    int     by;            // eGbEditOutputMove only
} tGbEditRequest;

// notes §2
int gb_device_slot(double normalized);             // normalised -> slot index
double gb_device_normalized(int slot);             // slot index -> normalised
// plays: the devices there are to play out of, a list of their own; otherwise those to capture
int gb_device_count(bool plays);                   // how many slots point at something real
int gb_device_channels(bool plays, int index);     // channels on that slot; 0 = not known
void gb_device_name(bool plays, int slot, char * out, unsigned long len);
int gb_slot_for_uid(bool plays, const char * uid); // -1 when the device is not present
void gb_device_list_invalidate(void);              // after a change, so the next read is fresh

void gb_draw_init(void);
void gb_draw_set_status_slot(int slot);
void gb_draw_set_instrument(bool instrument);
void gb_draw_frame(int pixelWidth, int pixelHeight);

// Hit test in LOGICAL units. Returns true when something was hit; request describes what the host
// should be told.
bool gb_draw_click(double x, double y, tGbEditRequest * request);
bool gb_draw_drag(double x, double y, tGbEditRequest * request);      // the Trim bar held since the click - trim.h notes §2 - or a row of the order
bool gb_draw_release(tGbEditRequest * request);                       // true: the row let go has a new place (notes §32)
bool gb_draw_holding(void);                                           // the last click took hold of a row

// Where the pointer is, in canvas coordinates. Fed by the view on every move so an open drop-down
// can highlight the item under it; harmless to call when no menu is open.
void gb_draw_set_mouse(double x, double y);
bool gb_draw_key(void * user, int glfwKey, unsigned int codepoint, bool isRepeat); // ? turns the tooltips on and off
void gb_draw_set_pointed(bool pointed);                                            // before each frame: the pointer is over this editor

// Is a drop-down open? The view uses it to decide whether a plain mouse move needs a repaint.
bool gb_draw_menu_active(void);

// Current parameter values, so the editor draws what the host believes rather than its own idea.
void gb_draw_set_values(double device, double rate, double frames, double trim, double mode, double firstChannel, double midiDest, double offset, double midiChannel, double testNote, double source);

// The Extra Latency row and the Align role's report - gbAlign notes §1.
typedef struct {
    double         extraLatency;    // normalised
    bool           aligning;        // the effect is in the Align role
    bool           playing;         // ... or plays this track out of a device (params notes §8)
    bool           bypassed;
    bool           passOn;          // playing out, and the host gets the sound as well
    bool           autoSet;         // this instance's Extra Latency was set by an aligning one
    tGbAlignStatus status;          // the Align role's findings
} tGbDrawAlign;

void gb_draw_set_align(const tGbDrawAlign * align);
void gb_draw_set_outputs(const tGbOutputsView * outputs);     // playing out only

#ifdef __cplusplus
}
#endif

#endif // GB_DRAW_H
