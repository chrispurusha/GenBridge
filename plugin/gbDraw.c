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
// Notes: Docs/code-notes/gbDraw.c.md - "// notes §k" refers there.

// notes §1

#include <math.h>      // round, to snap the offset to the fine grid after a coarse step
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gbDraw.h"
#include "gbClockSetup.h"
#include "gbMidi.h"
#include "gbParams.h"
#include "../poc/trimBar.h"      // and trim.h
#include "gbStatus.h"

#include "device.h"
#include "synthlibDefs.h"
#include "synthlibGlobals.h"
#include "geometry.h"
#include "synthlibHost.h"
#include "synthlibTypes.h"
#include "utilsGraphics.h"
#include "contextMenu.h"
#include "menuBar.h"
#include "alertDialog.h"
#include "synthlibUpdate.h"
#include "inputState.h"
#include "prefs.h"
#include "tooltip.h"
#include "gbHelp.h"
#include "synthlibVersion.h"
#include "synthlibTypes.h"

#ifndef GB_VERSION_STRING
#define GB_VERSION_STRING    "0.1.0"
#endif

#if defined (__linux__)
#include "synthlibFontLinux.h"
#define FONT_PATH            (synthlib_linux_font_path())
#else
#define FONT_PATH            "/System/Library/Fonts/Supplemental/Arial.ttf"
#endif
#define FONT_PRELOAD_SIZE    (16.0)

#define ROW_H                (26.0)
#define LABEL_W              (74.0)
#define ARROW_W              (22.0)
#define TEXT_H               (13.0)

// The lists the stepper parameters index into. These must agree with the processor's own mapping,
// which is why both read them from here rather than each keeping a copy.
// The stepper lists are defined in gbParams.c, beside the parameter table that scales them.

static bool   gFontReady = false;

// notes §2
#define GB_MENU_BG    ((tRgb){0.22, 0.22, 0.24})

static tCoord gMouse     = {0.0, 0.0};

static bool   gPointed   = false;       // the pointer is over this editor, not another

static void gb_mouse_coord(tCoord * coord) {
    if (coord != NULL) {
        *coord = gMouse;
    }
}

void gb_draw_set_mouse(double x, double y) {
    gMouse.x = x;
    gMouse.y = y;
}

void gb_draw_set_pointed(bool pointed) {
    gPointed = pointed;
}

bool gb_draw_menu_active(void) {
    return gContextMenu.active;
}

// What a menu selection produced, picked up by gb_draw_click() on the click that made it. The action
// callback carries only an index, so the menu that is open has to be recorded alongside it - the
// same "keep it in your own app-local struct" arrangement contextMenu.h describes for G2Alike.
static tGbEdit   gMenuFor    = eGbEditNone;
static int       gMenuChoice = -1;

// Labels must outlive the click that opens the menu: tMenuItem holds a const char *, it does not
// copy. One buffer per slot, filled when the menu is built.
#define GB_MENU_MAX      (GB_DEVICE_SLOTS + 1)
#define GB_MENU_LABEL    (64)

static char      gMenuLabels[GB_MENU_MAX][GB_MENU_LABEL];
static int       gMenuRate[GB_MENU_MAX];     // which of gGbRates each line is: a device's own are not all of them
static tMenuItem gMenuItems[GB_MENU_MAX];

static void gb_menu_action(int index) {
    gMenuChoice = index;
}

// A menu wide enough for the longest name it holds would swallow the panel, so the cell width is
// capped and long names are simply truncated by the renderer's own clipping. Two columns is what
// fits GB_PANEL_W at that width; beyond what two columns hold, the arrows remain the way through.
static void gb_open_menu(tGbEdit which, int count, tRectangle anchor) {
    int columns = 1;

    if (count > GB_MENU_MAX - 1) {
        count = GB_MENU_MAX - 1;
    }

    for (int i = 0; i < count; i++) {
        gMenuItems[i].label            = gMenuLabels[i];
        gMenuItems[i].colour           = GB_MENU_BG;
        gMenuItems[i].action           = gb_menu_action;
        gMenuItems[i].param            = (uint32_t)i;
        gMenuItems[i].subMenu          = NULL;
        gMenuItems[i].subMenuColumns   = 0;
        gMenuItems[i].subMenuCellWidth = 0.0;
    }

    gMenuItems[count].label  = NULL;
    gMenuItems[count].action = NULL;

    // 22 px a row (STANDARD_TEXT_HEIGHT + 5*2). Two columns once one would not fit the canvas.
    if ((count * 22) > (int)(GB_CANVAS_H - 40.0)) {
        columns = 2;
    }
    gMenuFor                 = which;
    gMenuChoice              = -1;
    open_context_menu(below_rect(anchor), gMenuItems, (uint32_t)columns, 210.0);
}

// Set by the view before every frame rather than once at creation: like the status slot, one editor
// must not answer for another's. With an effect and an instrument both open, whichever drew last
// would otherwise decide the layout for both.
static bool         gInstrument = false;

void gb_draw_set_instrument(bool instrument) {
    gInstrument = instrument;
}
static double       gDevice     = 0.0;
static double       gRate       = 0.0;
static double       gFrames     = 0.0;
static double       gTrim       = 0.8; // 0 dB on trim.h's scale - see trim_unity()
static double       gMode       = 1.0;
static double       gFirst      = 0.0;
static double       gMidiDest   = 0.0;
static double       gOffset     = 0.5;
static double       gTestNote   = 60.0 / 127.0;
static double       gMidiChan   = 0.0;
static double       gSource     = 0.0; // 0 = an audio device, 1 = the host's own input

static tGbDrawAlign gAlign;

void gb_draw_set_align(const tGbDrawAlign * align) {
    gAlign = *align;
}


// Which processor's figures this panel shows. -1 until the host has connected the two ends, which
// it may do before or after the editor opens - so the panel simply shows no live figures until it
// knows, rather than showing another instance's.
static int          gStatusSlot = -1;

void gb_draw_set_status_slot(int slot) {
    gStatusSlot = slot;
}

// notes §3
#define ROW_TOP     (GB_MENU_BAR_H + 56.0)
#define ROW_STEP    (36.0)

// notes §4
typedef enum {
    eRowSource = 0,
    eRowDevice,
    eRowRate,
    eRowFrames,
    eRowMode,
    eRowFirstChannel,
    eRowMidiDest,
    eRowMidiChannel,
    eRowCount
} tGbRow;

// Where a row actually sits. The first row is the instrument's Source and the effect's Role.
static int row_of(tGbRow which) {
    return (int)which;
}

static int row_count(void) {
    // The effect drops the two MIDI rows.
    return gInstrument ? (int)eRowCount : ((int)eRowCount - 2);
}

static double row_y(int row) {
    return ROW_TOP + (ROW_STEP * (double)row);
}

// Where the block of steppers ends, and everything below it begins.
static double rows_bottom(void) {
    return row_y(row_count() - 1) + ROW_STEP;
}

static double measure_y(void) {
    return rows_bottom() + 8.0;
}

static double offset_y(void) {
    return measure_y() + 34.0;
}

static double extra_y(void) {
    return measure_y();
}                                                          // the effect's Extra Latency or Align row

static double telemetry_y(void) {
    return (gInstrument ? offset_y() : extra_y()) + 42.0;
}

// notes §5
static bool row_is_menu(int row) {
    (void)row;
    return true;    // every stepper row is a drop-down; the offset below them keeps its arrows
}

// notes §6
static bool row_live(tGbRow which) {
    // An aligning effect captures nothing, so its device rows go grey as host input's do
    if (gInstrument ? (gSource < 0.5) : !gAlign.aligning) {
        return true;
    }

    switch (which) {
        case eRowDevice:
        case eRowRate:
        case eRowFrames:
        case eRowMode:
        case eRowFirstChannel:
            return false;

        default:
            return true;
    }
}

static tRectangle row_prev(int row) {
    return (tRectangle){{
                            LABEL_W, row_y(row)
                        }, {
                            ARROW_W, ROW_H - 6.0
                        }
    };
}

static tRectangle row_next(int row) {
    return (tRectangle){{
                            GB_PANEL_W - 30.0 - ARROW_W, row_y(row)
                        }, {
                            ARROW_W, ROW_H - 6.0
                        }
    };
}

static tRectangle row_value(int row) {
    double x     = row_is_menu(row) ? LABEL_W : (LABEL_W + ARROW_W + 6.0);
    double right = row_is_menu(row) ? (GB_PANEL_W - 30.0) : (GB_PANEL_W - 36.0 - ARROW_W);

    return (tRectangle){{
                            x, row_y(row)
                        }, {
                            right - x, ROW_H - 6.0
                        }
    };
}



// notes §7
#define GB_OFFSET_STEP_FINE_MS      (0.1)
#define GB_OFFSET_STEP_COARSE_MS    (1.0)

#define OFFSET_VALUE_W              (56.0)     // "-100.0 ms" with room around it

// notes §8
#define OFFSET_GAP                  (10.0)

#define PASS_ON_LABEL               "Pass on to host"
#define MEASURE_LABEL               "Measure"
#define BUTTON_H                    (18.0)

static tRectangle pass_on_button(void) {
    return (tRectangle){{
                            450.0, extra_y() + 4.0
                        }, {
                            24.0, 12.0
                        }
    };
}

// draw_button() renders its label at the RECTANGLE'S OWN HEIGHT, not at some smaller text size, and
// then draws the box a margin larger than what it was passed. Sizing the width from TEXT_H got both
// of those wrong at once and the word ran out of its box.
static tRectangle measure_button(void) {
    return (tRectangle){{
                            LABEL_W, measure_y()
                        },
                        {
                            get_text_width(MEASURE_LABEL, BUTTON_H, eCache), BUTTON_H
                        }
    };
}

// What draw_button actually paints, and therefore what a click has to land in.
static tRectangle measure_bounds(void) {
    return draw_button_bounds(measure_button());
}

// notes §9
#define NOTE_ARROW_W    (20.0)
#define NOTE_VALUE_W    (34.0)
#define NOTE_GAP        (6.0)
#define NOTE_X          (356.0)

static tRectangle note_arrow(int slot) {
    double x = NOTE_X + ((double)slot * (NOTE_ARROW_W + NOTE_GAP + 4.0));

    if (slot >= 2) {
        x += NOTE_VALUE_W + NOTE_GAP;
    }
    return (tRectangle){{
                            x, measure_y()
                        }, {
                            NOTE_ARROW_W, BUTTON_H
                        }
    };
}

static tRectangle note_value_box(void) {
    return (tRectangle){{
                            NOTE_X + (2.0 * (NOTE_ARROW_W + NOTE_GAP + 4.0)), measure_y()
                        },
                        {
                            NOTE_VALUE_W, BUTTON_H
                        }
    };
}

// C-2 IS NOTE 0 - middle C as C3, which is what the hardware this is pointed at prints on its own
// screen. Naming note 0 "C-1" instead would put a user an octave out on the one device that made
// this control necessary.
static void note_name(int note, char * out, unsigned long len) {
    static const char *const kName[12] = {
        "C",  "C#", "D",  "D#", "E",  "F",
        "F#", "G",  "G#", "A",  "A#", "B"
    };

    note = (note < 0) ? 0 : ((note > 127) ? 127 : note);
    snprintf(out, len, "%s%d", kName[note % 12], (note / 12) - 2);
}

// notes §10
static tRectangle offset_arrow(int slot) {
    double x = LABEL_W + ((double)slot * (ARROW_W + OFFSET_GAP));

    if (slot >= 2) {
        x += OFFSET_VALUE_W + OFFSET_GAP;
    }
    return (tRectangle){{
                            x, offset_y()
                        }, {
                            ARROW_W, 20.0
                        }
    };
}

static tRectangle offset_value_box(void) {
    return (tRectangle){{
                            LABEL_W + (2.0 * (ARROW_W + OFFSET_GAP)), offset_y()
                        },
                        {
                            OFFSET_VALUE_W, 20.0
                        }
    };
}

// The effect's Extra Latency arrows: the offset's geometry, on its own row.
static tRectangle extra_arrow(int slot) {
    tRectangle r = offset_arrow(slot);

    r.coord.y = extra_y();
    return r;
}

static tRectangle extra_value_box(void) {
    tRectangle r = offset_value_box();

    r.coord.y = extra_y();
    return r;
}

#define GB_EXTRA_STEP_FINE_MS      (1.0)
#define GB_EXTRA_STEP_COARSE_MS    (10.0)

#define REALIGN_LABEL              "Re-align"

static tRectangle realign_button(void) {
    return (tRectangle){{
                            LABEL_W, extra_y()
                        }, {
                            get_text_width(REALIGN_LABEL, BUTTON_H, eCache), BUTTON_H
                        }
    };
}

static tRectangle realign_bounds(void) {
    return draw_button_bounds(realign_button());
}

static bool hit(tRectangle r, double x, double y) {
    return (x >= r.coord.x) && (x <= (r.coord.x + r.size.w))
           && (y >= r.coord.y) && (y <= (r.coord.y + r.size.h));
}

// notes §11
static tDeviceInfo gCachedList[DEVICE_MAX];
static uint32_t    gCachedCount = 0;
static double      gCachedAt    = -1000.0;
static bool        gCacheValid  = false;

static double monotonic_seconds(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (double)ts.tv_sec + ((double)ts.tv_nsec * 1e-9);
}

// notes §12
static const tDeviceInfo * device_list(uint32_t * count) {
    double now = monotonic_seconds();

    if (!gCacheValid || ((now - gCachedAt) > 30.0)) {
        gCachedCount = device_enumerate(gCachedList, DEVICE_MAX);
        gCachedAt    = now;
        gCacheValid  = true;
    }
    *count = gCachedCount;

    return gCachedList;
}

static uint32_t channels_of(const tDeviceInfo * device, bool plays) {
    return plays ? device->outputChannels : device->inputChannels;
}

void gb_device_list_invalidate(void) {
    gCacheValid = false;
}

int gb_slot_for_uid(bool plays, const char * uid) {
    uint32_t            count = 0;
    const tDeviceInfo * list  = device_list(&count);
    int                 seen  = 1;      // slot 0 is None - see gb_resolve_slot() in gbBridge.c

    if ((uid == NULL) || (uid[0] == '\0')) {
        return -1;
    }

    for (uint32_t i = 0; i < count; i++) {
        if (channels_of(&list[i], plays) == 0) {
            continue;
        }

        if (strcmp(list[i].uid, uid) == 0) {
            return seen;
        }
        seen++;
    }

    return -1;
}

int gb_device_slot(double normalized) {
    int slot = (int)((normalized * (double)(GB_DEVICE_SLOTS - 1)) + 0.5);

    if (slot < 0) {
        slot = 0;
    } else if (slot > (GB_DEVICE_SLOTS - 1)) {
        slot = GB_DEVICE_SLOTS - 1;
    }
    return slot;
}

double gb_device_normalized(int slot) {
    return (double)slot / (double)(GB_DEVICE_SLOTS - 1);
}

// How many input-capable devices there are. The device parameter is normalised across a FIXED slot
// count, so this is only used to stop the arrows walking past the end of the real list.
int gb_device_count(bool plays) {
    uint32_t            count = 0;
    const tDeviceInfo * list  = device_list(&count);
    int                 found = 1;      // None is always selectable, so it always counts

    for (uint32_t i = 0; i < count; i++) {
        if (channels_of(&list[i], plays) > 0) {
            found++;
        }
    }

    return found;
}

// notes §13
static const tDeviceInfo * device_at(bool plays, int index) {
    uint32_t            count = 0;
    const tDeviceInfo * list  = device_list(&count);
    int                 seen  = 1;      // slot 0 is None - see gb_resolve_slot() in gbBridge.c

    for (uint32_t i = 0; (index > 0) && (i < count); i++) {
        if ((channels_of(&list[i], plays) > 0) && (seen++ == index)) {
            return &list[i];
        }
    }

    return NULL;
}

int gb_device_channels(bool plays, int index) {
    const tDeviceInfo * device = device_at(plays, index);

    return (device != NULL) ? (int)channels_of(device, plays) : 0;       // 0 means "unknown" to the callers
}

void gb_device_name(bool plays, int index, char * out, unsigned long len) {
    uint32_t            count = 0;
    const tDeviceInfo * list  = device_list(&count);
    int                 seen  = 1;      // slot 0 is None - see gb_resolve_slot() in gbBridge.c

    snprintf(out, len, "%s", "None");

    if (index <= 0) {
        return;
    }

    for (uint32_t i = 0; i < count; i++) {
        if (channels_of(&list[i], plays) == 0) {
            continue;
        }

        if (seen == index) {
            snprintf(out, len, "%s", list[i].name);
            return;
        }
        seen++;
    }
}

// Kept for the rows that genuinely do step across a short fixed list.

void gb_draw_set_values(double device, double rate, double frames, double trim,
                        double mode, double firstChannel, double midiDest, double offset,
                        double midiChannel, double testNote, double source) {
    gSource   = source;
    gMidiDest = midiDest;
    gOffset   = offset;
    gMidiChan = midiChannel;
    gTestNote = testNote;
    gDevice   = device;
    gRate     = rate;
    gFrames   = frames;
    gTrim     = trim;
    gMode     = mode;
    gFirst    = firstChannel;
}

// ---- the menu bar ----
static void action_check_for_updates(int index) {
    (void)index;
    synthlib_update_check_now();
}

static void action_about(int index) {
    (void)index;
    synthlib_set_app_info(GB_VERSION_STRING, __DATE__ " " __TIME__);
    show_alert("About", synthlib_about_text("GenBridge"));
}

static void action_tooltips(int index) {
    (void)index;
    tooltip_turn(!tooltip_on());
    prefs_set_int("tooltips", tooltip_on() ? 1 : 0);
}

bool gb_draw_key(void * user, int glfwKey, unsigned int codepoint, bool isRepeat) {
    (void)user;
    (void)glfwKey;

    if (isRepeat || cmd_modifier_held() || ctrl_modifier_held() || gContextMenu.active || alert_dialog_active() || !tooltip_key(codepoint)) {
        return false;
    }
    prefs_set_int("tooltips", tooltip_on() ? 1 : 0);
    return true;
}

static void action_guide(int index) {
    synthlib_open_url((index == 0) ? GB_GUIDE_PLAYING_OUT : GB_GUIDE_RECORDING);
}

static void clock_install_confirmed(bool confirmed) {
    if (confirmed) {
        gb_clock_setup(true);
    }
}

static void clock_remove_confirmed(bool confirmed) {
    if (confirmed) {
        gb_clock_setup(false);
    }
}

static void action_clock(int index) {
    if (gb_clock_busy()) {
        show_alert("GenBridge Clock", "It is being installed or removed now. Wait a few seconds.");
    } else if (gContextMenu.items[index].param == 0) {
        show_confirm("Install GenBridge Clock", "An optional sound device with no hardware behind it, for your DAW to run from, so it does not depend on any card.\n\n"
                     "ALL SOUND ON THE MAC STOPS for a few seconds, and your DAW may need its audio device chosen again. Save your work first. macOS will ask for your password.",
                     "Install", clock_install_confirmed);
    } else {
        show_confirm("Remove GenBridge Clock", "If your DAW runs from GenBridge Clock, choose another audio device in it first.\n\n"
                     "ALL SOUND ON THE MAC STOPS for a few seconds. Save your work first. macOS will ask for your password.", "Remove", clock_remove_confirmed);
    }
}

static void show_clock_answer(void) {
    char text[512];
    bool ok;

    if (!alert_dialog_active() && gb_clock_answer(&ok, text, sizeof(text))) {
        show_alert(ok ? "GenBridge Clock" : "GenBridge Clock: a problem", text);
    }
}

static void open_help_menu(tCoord anchor) {
    static tMenuItem items[8];
    int              n = 5;

    items[0] = (tMenuItem){
        "Guide: Playing Out of Another Device...", (tRgb)RGB_GREY_3, action_guide, 0, NULL, 0, 0.0, NULL
    };
    items[1] = (tMenuItem){
        "Guide: Recording in Live...", (tRgb)RGB_GREY_3, action_guide, 1, NULL, 0, 0.0, NULL
    };
    items[2] = (tMenuItem){
        tooltip_menu_label(), (tRgb)RGB_GREY_3, action_tooltips, 0, NULL, 0, 0.0, NULL
    };
    items[3] = (tMenuItem){
        "Check for Updates...", (tRgb)RGB_GREY_3, action_check_for_updates, 0, NULL, 0, 0.0, NULL
    };
    items[4] = (tMenuItem){
        "About GenBridge...", (tRgb)RGB_GREY_3, action_about, 0, NULL, 0, 0.0, NULL
    };

    if (gb_clock_can_install()) {
        items[n++] = (tMenuItem){
            gb_clock_installed() ? "Update GenBridge Clock..." : "Install GenBridge Clock...", (tRgb)RGB_GREY_3, action_clock, 0, NULL, 0, 0.0, NULL
        };

        if (gb_clock_installed()) {
            items[n++] = (tMenuItem){
                "Remove GenBridge Clock...", (tRgb)RGB_GREY_3, action_clock, 1, NULL, 0, 0.0, NULL
            };
        }
    }
    items[n] = (tMenuItem){
        NULL, (tRgb)RGB_BLACK, NULL, 0, NULL, 0, 0.0, NULL
    };
    open_context_menu(anchor, items, 0, 0.0);
}

static const tMenuBarItem gMenuBar[] = {
    {"Help", open_help_menu},
    {NULL,   NULL          },
};

static tRectangle menu_bar_rect(void) {
    return (tRectangle){{
                            0.0, 0.0
                        }, {
                            GB_CANVAS_W, GB_MENU_BAR_H
                        }
    };
}

void gb_draw_init(void) {
    prefs_init("GenBridge");
    tooltip_turn(prefs_get_int("tooltips", 1) != 0);
    render_backend_init();

    // The renderer is TOLD what the colours mean rather than including an application's defs.h.
    // Values come from SynthLib's own synthlibDefs.h so the plug-in cannot drift from the siblings.
    configure_synthlib_theme((tSynthLibTheme){
        .topBarHeight   = 0.0,                       // no menu bar in this panel
        .orange1        = (tRgb)RGB_ORANGE_1,
        .orange2        = (tRgb)RGB_ORANGE_2,
        .greenOn        = (tRgb)RGB_GREEN_ON,
        .backgroundGrey = (tRgb)RGB_BACKGROUND_GREY,
    });

    // contextMenu.c reaches back for the pointer position through this rather than declaring its own
    // extern - see synthlibHost.h. The redraw half is already covered by SynthLib/plugin/pluginStubs.c. No
    // pointerCaptured predicate: this panel never hides the pointer for a drag.
    synthlib_host_init((tSynthLibHost){.mouseCoord = gb_mouse_coord, .pointerCaptured = NULL});

    gFontReady = preload_glyph_textures(FONT_PATH, FONT_PRELOAD_SIZE);
}

// gbHelp.h's words for one thing drawn, with its name over them
static void tip(tRectangle area, const char * section, const char * name) {
    char         text[420];
    const char * help = tooltip_wanted(area) ? synthlib_help_find(kGbHelp, sizeof(kGbHelp) / sizeof(kGbHelp[0]), NULL, section, name) : NULL;

    if (help != NULL) {
        snprintf(text, sizeof(text), "%s\n%s", name, help);
        tooltip_at(area, text);
    }
}

static void tip_row(double y, double h, const char * name) {
    tip((tRectangle){{20.0, y}, {GB_PANEL_W - 50.0, h}}, "ROW", name);
}

static void tip_arrows(tRectangle first, tRectangle last, const char * name) {
    tip((tRectangle){first.coord, {(last.coord.x + last.size.w) - first.coord.x, first.size.h}}, "BUTTON", name);
}

static void label(double x, double y, const char * text) {
    set_rgb_colour((tRgb){0.72, 0.72, 0.74});
    render_text(mainArea, (tRectangle){{x, y}, {0.0, TEXT_H}}, text);
}

static void value_box(int row, const char * text, bool live) {
    tRectangle box = row_value(row);

    set_rgb_colour(live ? (tRgb){0.16, 0.16, 0.18}
                                                     : (tRgb){0.22, 0.22, 0.24});
    render_rectangle(mainArea, box);

    // A DIM VALUE IS STILL A VALUE. What a greyed row shows is what the plug-in would go back to,
    // which is worth reading - so it drops a tier rather than blanking, the same treatment the
    // sibling projects' panels give a figure that is held rather than live.
    set_rgb_colour(live ? (tRgb){0.92, 0.92, 0.94}
                                                     : (tRgb){0.48, 0.48, 0.50});
    render_text(mainArea, (tRectangle){{box.coord.x + 8.0, box.coord.y + 5.0}, {0.0, TEXT_H}}, text);
}

static void stepper_row(tGbRow which, const char * labelText, const char * valueText) {
    int  row  = row_of(which);
    bool live = row_live(which);

    if (live) {
        label(20.0, row_y(row) + 5.0, labelText);
    } else {
        set_rgb_colour((tRgb){0.46, 0.46, 0.48});
        render_text(mainArea, (tRectangle){{20.0, row_y(row) + 5.0}, {0.0, TEXT_H}}, labelText);
    }

    if (!row_is_menu(row)) {
        draw_button(mainArea, row_prev(row), "<", (tRgb){0.30, 0.30, 0.33});
        draw_button(mainArea, row_next(row), ">", (tRgb){0.30, 0.30, 0.33});
    }
    value_box(row, valueText, live);
    tip_row(row_y(row), ROW_H - 6.0, labelText);
}

// notes §14
#define STAT_VALUE_DX      (52.0)

// notes §15
#define GB_CAPTION_GREY    {0.60, 0.60, 0.63}

static void stat(double x, double y, const char * name, const char * value) {
    set_rgb_colour((tRgb)GB_CAPTION_GREY);
    render_text(mainArea, (tRectangle){{x, y}, {0.0, 11.0}}, name);

    set_rgb_colour((tRgb){0.70, 0.70, 0.73});
    render_text(mainArea, (tRectangle){{x + STAT_VALUE_DX, y}, {0.0, 11.0}}, value);

    // Two columns where the value has two parts. Never by how wide the value is: a place that changes starts the wait again
    bool wide = (strcmp(name, "device") == 0) || (strcmp(name, "measured") == 0) || (strcmp(name, "in use") == 0);

    tip((tRectangle){{x, y - 2.0}, {wide ? 240.0 : 120.0, 15.0}}, "FIGURE", name);
}

// ---- the meter: notes §34 ----
#define TRIM_X          (522.0)
#define TRIM_BOX_W      (48.0)
#define TRIM_W          (14.0)
#define METER_X         (584.0)
#define METER_TOP       (ROW_TOP + 26.0)
#define METER_H         (GB_CANVAS_H - METER_TOP - 22.0)
#define METER_BAR_W     (11.0)
#define METER_LOW       (-60.0)
#define METER_HIGH      (6.0)
#define METER_FALL      (26.0)       // dB a second
#define METER_HOLD      (1.5)        // seconds

typedef struct {
    double peak[2];                  // dB, falling
    double held[2];
    double heldAt[2];
    double top;                      // since it was last clicked
    double at;
} tMeter;

static tMeter gMeter[GB_STATUS_SLOTS];      // every open panel draws from here, each for its own slot
static bool   gMeterKnown[GB_STATUS_SLOTS];

static double decibels(double level) {
    return (level > 1.0e-6) ? (20.0 * log10(level)) : -120.0;
}

static double meter_y(double db) {
    db = (db < METER_LOW) ? METER_LOW : ((db > METER_HIGH) ? METER_HIGH : db);
    return METER_TOP + (METER_H * ((METER_HIGH - db) / (METER_HIGH - METER_LOW)));
}

static tRectangle meter_readout(void) {
    return (tRectangle){{
                            METER_X, ROW_TOP
                        }, {
                            62.0, 18.0
                        }
    };
}

// What of the bar lies between two levels, in the colours of its three zones
static void meter_bar(double x, double from, double to, double shade) {
    static const struct {
        double low;
        double high;
        tRgb   colour;
    } kZone[3] = {{METER_LOW, -6.0, {0.30, 0.85, 0.42}}, {-6.0, 0.0, {0.95, 0.78, 0.25}}, {0.0, METER_HIGH, {0.95, 0.27, 0.22}}};

    for (int z = 0; z < 3; z++) {
        double low  = fmax(from, kZone[z].low);
        double high = fmin(to, kZone[z].high);

        if (high > low) {
            set_rgb_colour((tRgb){kZone[z].colour.red * shade, kZone[z].colour.green * shade, kZone[z].colour.blue * shade});
            render_rectangle(mainArea, (tRectangle){{x, meter_y(high)}, {METER_BAR_W, meter_y(low) - meter_y(high)}});
        }
    }
}

static void meter_follow(tMeter * m, tGbStatus * status) {
    double now    = monotonic_seconds();
    double passed = now - m->at;
    double top[2] = {decibels(atomic_exchange(&status->topLeft, 0.0f)), decibels(atomic_exchange(&status->topRight, 0.0f))};
    bool   stale  = passed > 0.5;    // not looked at meanwhile: what was kept is old

    m->at = now;

    for (int c = 0; c < 2; c++) {
        double fallen = m->peak[c] - (METER_FALL * passed);

        if (stale) {
            top[c] = -120.0;
            fallen = -120.0;
        }
        m->peak[c] = fmax(top[c], fmax(fallen, -120.0));

        if (m->peak[c] >= m->held[c]) {
            m->held[c]   = m->peak[c];
            m->heldAt[c] = now;
        } else if ((now - m->heldAt[c]) > METER_HOLD) {
            m->held[c] = fmax(m->peak[c], m->held[c] - (METER_FALL * passed));
        }
        m->top = fmax(m->top, top[c]);
    }
}

// Upright, beside the meter and as tall
static tRectangle trim_track(void) {
    return (tRectangle){{
                            TRIM_X + ((TRIM_BOX_W - TRIM_W) / 2.0), METER_TOP
                        }, {
                            TRIM_W, METER_H
                        }
    };
}

static void column_caption(double x, double w, const char * text) {
    set_rgb_colour((tRgb)GB_CAPTION_GREY);
    render_text(mainArea, (tRectangle){{x + ((w - get_text_width(text, 11.0, eCache)) / 2.0), ROW_TOP - 15.0}, {0.0, 11.0}}, text);
}

static void draw_trim(void) {
    tRectangle track = trim_track();
    double     at    = track.coord.y + (track.size.h * (1.0 - gTrim));
    double     zero  = track.coord.y + (track.size.h * (1.0 - trim_unity()));
    char       text[32];

    column_caption(TRIM_X, TRIM_BOX_W, "Trim");
    set_rgb_colour((tRgb){0.16, 0.16, 0.18});
    render_rectangle(mainArea, (tRectangle){{TRIM_X, ROW_TOP}, {TRIM_BOX_W, 18.0}});
    render_rectangle(mainArea, track);
    set_rgb_colour((tRgb){0.35, 0.62, 0.85});
    render_rectangle(mainArea, (tRectangle){{track.coord.x, at}, {track.size.w, (track.coord.y + track.size.h) - at}});

    set_rgb_colour((tRgb){0.55, 0.55, 0.58});                         // 0 dB, both sides
    render_rectangle(mainArea, (tRectangle){{track.coord.x - 7.0, zero}, {5.0, 1.0}});
    render_rectangle(mainArea, (tRectangle){{track.coord.x + track.size.w + 2.0, zero}, {5.0, 1.0}});
    set_rgb_colour((tRgb){0.92, 0.92, 0.94});
    render_rectangle(mainArea, (tRectangle){{track.coord.x - 3.0, at - 1.5}, {track.size.w + 6.0, 3.0}});

    trim_text(gTrim, text, sizeof(text));
    render_text(mainArea, (tRectangle){{TRIM_X + ((TRIM_BOX_W - get_text_width(text, 11.0, eNoCache)) / 2.0), ROW_TOP + 4.0}, {0.0, 11.0}}, text);
    tip((tRectangle){{TRIM_X, ROW_TOP}, {TRIM_BOX_W, (METER_TOP + METER_H) - ROW_TOP}}, "ROW", "Trim");
}

static void draw_meter(tGbStatus * status) {
    static const int kMark[] = {6, 0, -6, -12, -18, -24, -30, -36, -42, -48, -54, -60};
    bool             live    = (status != NULL) && (gStatusSlot >= 0) && (gStatusSlot < GB_STATUS_SLOTS);
    tMeter           none    = {{-120.0, -120.0}, {-120.0, -120.0}, {0.0, 0.0}, -120.0, 0.0};
    tMeter *         m       = live ? &gMeter[gStatusSlot] : &none;
    char             text[16];

    if (live && !gMeterKnown[gStatusSlot]) {
        *m                       = none;
        gMeterKnown[gStatusSlot] = true;
    }

    if (live) {
        meter_follow(m, status);
    }

    for (int c = 0; c < 2; c++) {
        double x    = METER_X + ((METER_BAR_W + 2.0) * (double)c);
        double mean = live ? decibels(sqrt((double)atomic_load((c == 0) ? &status->meanLeft : &status->meanRight))) : -120.0;

        set_rgb_colour((tRgb){0.16, 0.16, 0.18});
        render_rectangle(mainArea, (tRectangle){{x, METER_TOP}, {METER_BAR_W, METER_H}});

        mean = fmin(mean, m->peak[c]);                 // the mean stops where the audio stopped; the peak falls
        meter_bar(x, mean, m->peak[c], 0.55);
        meter_bar(x, METER_LOW, mean, 1.0);

        if (m->held[c] > METER_LOW) {
            set_rgb_colour((m->held[c] > 0.0) ? (tRgb){1.0, 0.35, 0.30} : (tRgb){0.88, 0.88, 0.90});
            render_rectangle(mainArea, (tRectangle){{x, meter_y(m->held[c])}, {METER_BAR_W, 1.5}});
        }
    }

    for (unsigned i = 0; i < (sizeof(kMark) / sizeof(kMark[0])); i++) {
        double x = METER_X + (2.0 * METER_BAR_W) + 5.0;

        set_rgb_colour((tRgb){0.55, 0.55, 0.58});
        render_rectangle(mainArea, (tRectangle){{x, meter_y(kMark[i])}, {5.0, 1.0}});
        snprintf(text, sizeof(text), "%d", abs(kMark[i]));
        set_rgb_colour((kMark[i] == 0) ? (tRgb){0.92, 0.92, 0.94} : (tRgb)GB_CAPTION_GREY);
        render_text(mainArea, (tRectangle){{x + 9.0, meter_y(kMark[i]) - 4.5}, {0.0, 9.0}}, text);
    }

    column_caption(METER_X, 62.0, "Level");

    tRectangle box = meter_readout();

    set_rgb_colour((m->top > 0.0) ? (tRgb){0.75, 0.20, 0.17} : (tRgb){0.16, 0.16, 0.18});
    render_rectangle(mainArea, box);

    if (m->top > -100.0) {
        snprintf(text, sizeof(text), "%+.1f", m->top);
    } else {
        snprintf(text, sizeof(text), "%s", "-inf");
    }
    set_rgb_colour((tRgb){0.92, 0.92, 0.94});
    render_text(mainArea, (tRectangle){{box.coord.x + ((box.size.w - get_text_width(text, 11.0, eNoCache)) / 2.0), box.coord.y + 4.0}, {0.0, 11.0}}, text);
    tip(box, "ROW", "Peak");
    tip((tRectangle){{METER_X, METER_TOP}, {62.0, METER_H}}, "ROW", "Level");
}


// gbAlign notes §1 - what the Align role found, in words
static void align_text(char * line1, unsigned long len1, char * line2, unsigned long len2, tRgb * colour) {
    const tGbAlignStatus * a     = &gAlign.status;
    tGbStatus *            s     = gb_status(a->senderSlot);
    char                   who[96];
    const tRgb             grey  = {0.72, 0.72, 0.74};
    const tRgb             green = {0.45, 0.75, 0.50};
    const tRgb             amber = {0.85, 0.60, 0.25};

    if ((s != NULL) && (s->deviceName[0] != '\0')) {
        snprintf(who, sizeof(who), "the GenBridge on %s", s->deviceName);
    } else {
        snprintf(who, sizeof(who), "%s", "the GenBridge track");
    }
    line2[0] = '\0';
    *colour  = amber;

    switch (a->state) {
        case eGbAlignListening:
            snprintf(line1, len1, "%s", "listening - play something on the GenBridge track");
            *colour = grey;
            break;

        case eGbAlignNoSender:
            snprintf(line1, len1, "%s", "no GenBridge is capturing in this set");
            break;

        case eGbAlignNoAudio:
            snprintf(line1, len1, "%s", "nothing arriving here while GenBridge plays");
            snprintf(line2, len2, "%s", "Audio From the GenBridge track, Post FX, and Monitor In");
            break;

        case eGbAlignUnsure:
            snprintf(line1, len1, "%s", "cannot match the audio yet");
            snprintf(line2, len2, "%s", "play something with clear attacks");
            break;

        case eGbAlignAligned:
            snprintf(line1, len1, "aligned - %+.1f ms", a->lateMs);
            snprintf(line2, len2, "%s reports %.0f ms extra", who, a->extraMs);
            *colour = green;
            break;

        case eGbAlignAdjusting:
            snprintf(line1, len1, "%.1f ms late - correcting", a->lateMs);
            snprintf(line2, len2, "%s now reports %.0f ms extra", who, a->extraMs);
            *colour = grey;
            break;

        case eGbAlignHostStuck:
            snprintf(line1, len1, "still %.1f ms late after the change", a->lateMs);
            snprintf(line2, len2, "%s", "stop and restart playback so the host re-reads it");
            break;

        case eGbAlignHeldRecording:
            snprintf(line1, len1, "%.1f ms late - correcting after this take", a->lateMs);
            break;

        case eGbAlignTwoSenders:
            snprintf(line1, len1, "%s", "two GenBridges send the same audio");
            snprintf(line2, len2, "%s", "point one at another input to align");
            break;

        case eGbAlignAtLimit:
            snprintf(line1, len1, "%.1f ms late - beyond what Extra Latency can add", a->lateMs);
            snprintf(line2, len2, "%s is at %.0f ms", who, a->extraMs);
            break;
    }
}

// The effect's row below the level meters: Extra Latency when capturing, the Align report when aligning.
static void draw_effect_latency_row(char * buffer, unsigned long len) {
    if (gAlign.aligning) {
        char       line2[160];
        tRgb       colour;

        label(20.0, extra_y() + 4.0, "Align");
        draw_button(mainArea, realign_button(), REALIGN_LABEL, (tRgb){0.30, 0.42, 0.55});

        align_text(buffer, len, line2, sizeof(line2), &colour);

        tRectangle bounds = realign_bounds();
        double     textX  = bounds.coord.x + bounds.size.w + 14.0;

        set_rgb_colour(colour);
        render_text(mainArea, (tRectangle){{textX, extra_y() + 5.0}, {0.0, 11.0}}, buffer);
        set_rgb_colour((tRgb)GB_CAPTION_GREY);
        render_text(mainArea, (tRectangle){{textX, extra_y() + 21.0}, {0.0, 11.0}}, line2);
        tip_row(extra_y(), 34.0, "Align");
        tip(realign_bounds(), "BUTTON", REALIGN_LABEL);
        return;
    }

    if (gAlign.playing) {
        tGbStatus * status = gb_status(gStatusSlot);
        bool        open   = (status != NULL) && atomic_load(&status->active);
        int         rate   = open ? atomic_load(&status->hostRate) : 0;

        label(20.0, extra_y() + 4.0, "Delay");
        set_rgb_colour((tRgb){0.92, 0.92, 0.94});

        if (rate > 0) {
            snprintf(buffer, len, "%.1f ms from here to the output", 1000.0 * (double)(atomic_load(&status->ringSamples)
                                                                                       + atomic_load(&status->deviceSamples) + atomic_load(&status->filterSamples)) / (double)rate);
        } else {
            snprintf(buffer, len, "%s", "-");
        }
        render_text(mainArea, (tRectangle){{LABEL_W, extra_y() + 5.0}, {0.0, 11.0}}, buffer);
        tip((tRectangle){{20.0, extra_y()}, {260.0, 20.0}}, "ROW", "Delay");

        set_rgb_colour((tRgb)GB_CAPTION_GREY);
        render_text(mainArea, (tRectangle){{340.0, extra_y() + 5.0}, {0.0, 11.0}}, PASS_ON_LABEL);
        draw_button(mainArea, pass_on_button(), gAlign.passOn ? "On" : "Off", gAlign.passOn ? (tRgb){0.30, 0.42, 0.55} : (tRgb){0.30, 0.30, 0.33});
        tip((tRectangle){{340.0, extra_y()}, {150.0, 20.0}}, "ROW", PASS_ON_LABEL);
        return;
    }
    static const char *const kArrow[4] = {"<<", "<", ">", ">>"};

    label(20.0, extra_y() + 4.0, "Extra");

    for (int slot = 0; slot < 4; slot++) {
        draw_button(mainArea, extra_arrow(slot), kArrow[slot], (tRgb){0.30, 0.30, 0.33});
    }

    tRectangle               valueBox  = extra_value_box();

    snprintf(buffer, len, "%.0f ms", gAlign.extraLatency * GB_EXTRA_LATENCY_MAX_MS);
    set_rgb_colour((tRgb){0.92, 0.92, 0.94});

    // eNoCache: a formatted buffer, and the cache is keyed on the pointer
    double                   textW     = get_text_width(buffer, 11.0, eNoCache);

    render_text(mainArea, (tRectangle){{valueBox.coord.x + ((valueBox.size.w - textW) / 2.0), extra_y() + 6.0},
                                       {0.0, 11.0}
                }, buffer);

    set_rgb_colour((tRgb)GB_CAPTION_GREY);

    if (gAlign.autoSet) {
        snprintf(buffer, len, "%s", "set by Align on the recording track");
        set_rgb_colour((tRgb){0.45, 0.75, 0.50});
    } else if (gAlign.extraLatency > 0.0) {
        snprintf(buffer, len, "%s", "reported on top of GenBridge's own");
    } else {
        snprintf(buffer, len, "%s", "for Live's delay compensation");
    }
    render_text(mainArea, (tRectangle){{270.0, extra_y() + 6.0}, {0.0, 11.0}}, buffer);
    tip_row(extra_y(), 20.0, "Extra");
    tip_arrows(extra_arrow(0), extra_arrow(3), "Extra latency");
}

// Under the popups, and not at all while one is open
// ---- the order of preference, playing out - notes §32 ----
#define OUTPUTS_ROW_H     (16.0)
#define OUTPUTS_TEXT_H    (11.0)

static tGbOutputsView gOutputs;

static struct {
    bool   held;
    int    statusSlot;              // whose editor: every open one draws from here
    char   uid[DEVICE_UID_LEN];     // the list can change while it is held
    double grabbed;
    double y;
}                     gOutputDrag;

void gb_draw_set_outputs(const tGbOutputsView * outputs) {
    gOutputs = *outputs;
}

static double outputs_y(int i) {                                      // -1: the heading
    return telemetry_y() + 84.0 + (OUTPUTS_ROW_H * (double)i);
}

static tRectangle output_button(int i, tGbEdit which) {
    double x = (which == eGbEditOutputUp) ? 384.0 : ((which == eGbEditOutputDown) ? 410.0 : 450.0);
    double w = (which == eGbEditOutputUp) ? 14.0 : ((which == eGbEditOutputDown) ? 28.0 : 36.0);

    return (tRectangle){{
                            x, outputs_y(i)
                        }, {
                            w, 9.0
                        }
    };
}

static bool output_button_there(int i, tGbEdit which) {
    switch (which) {
        case eGbEditOutputUp:
            return i > 0;

        case eGbEditOutputDown:
            return (i + 1) < gOutputs.list.count;

        default:
            return true;
    }
}

static bool any_output_connected(void) {
    for (int i = 0; i < gOutputs.list.count; i++) {
        if (gb_slot_for_uid(true, gOutputs.list.entry[i].uid) > 0) {
            return true;
        }
    }

    return false;
}

static tRectangle output_row(int i) {                                 // what can be taken hold of: up to the buttons
    return (tRectangle){{
                            6.0, outputs_y(i) - 3.0
                        }, {
                            368.0, OUTPUTS_ROW_H
                        }
    };
}

// The row held and how far it has been taken; false: none
static bool output_dragged(int * from, int * by) {
    int at = (gOutputDrag.held && (gOutputDrag.statusSlot == gStatusSlot)) ? gb_outputs_find(&gOutputs.list, gOutputDrag.uid) : -1;

    if (at < 0) {
        return false;
    }
    int to = at + (int)lround((gOutputDrag.y - gOutputDrag.grabbed) / OUTPUTS_ROW_H);

    to    = (to < 0) ? 0 : ((to >= gOutputs.list.count) ? (gOutputs.list.count - 1) : to);
    *from = at;
    *by   = to - at;
    return true;
}

static void draw_outputs(const tGbStatus * status) {
    static const struct {
        tGbEdit      which;
        const char * name;
    }          kButton[3] = {{eGbEditOutputUp, "Up"}, {eGbEditOutputDown, "Down"}, {eGbEditOutputForget, "Forget"}};
    char       text[96];
    tGbOutputs shown      = gOutputs.list; // while one is dragged, in the order it would be left in
    int        from = 0, by = 0;
    bool       dragged    = output_dragged(&from, &by);

    if (dragged) {
        (void)gb_outputs_move(&shown, from, by);
    }
    set_rgb_colour((tRgb)GB_CAPTION_GREY);
    render_text(mainArea, (tRectangle){{20.0, outputs_y(-1)}, {0.0, OUTPUTS_TEXT_H}},
                (gOutputs.list.count == 0) ? "Order of preference: each Device you choose is remembered here"
                : (gOutputs.returned ? "Order of preference - a more preferred one is back, and is taken when the host stops"
                   : "Order of preference - the first that is connected is used"));
    tip((tRectangle){{20.0, outputs_y(-1) - 2.0}, {330.0, OUTPUTS_ROW_H * (double)(gOutputs.list.count + 1)}}, "ROW", "Order of preference");

    for (int i = 0; i < shown.count; i++) {
        int  slot   = gb_slot_for_uid(true, shown.entry[i].uid);
        bool in_use = (slot > 0) && (slot == gb_device_slot(gDevice)) && (status != NULL) && atomic_load(&status->active);

        if (dragged && (i == (from + by))) {
            set_rgb_colour((tRgb){0.27, 0.27, 0.31});
            render_rectangle(mainArea, output_row(i));
        }

        if (shown.count > 1) {                                        // the grip
            set_rgb_colour((tRgb){0.42, 0.42, 0.45});

            for (int line = 0; line < 3; line++) {
                render_rectangle(mainArea, (tRectangle){{9.0, outputs_y(i) + 2.0 + (3.0 * (double)line)}, {7.0, 1.0}});
            }
        }
        set_rgb_colour(in_use ? (tRgb){0.45, 0.75, 0.50}
                                                         : ((slot > 0) ? (tRgb){0.92, 0.92, 0.94}
                                                                                                  : (tRgb){0.48, 0.48, 0.50}));
        snprintf(text, sizeof(text), "%d  %.38s", i + 1, (shown.entry[i].name[0] != '\0') ? shown.entry[i].name : shown.entry[i].uid);
        render_text(mainArea, (tRectangle){{20.0, outputs_y(i)}, {0.0, OUTPUTS_TEXT_H}}, text);
        render_text(mainArea, (tRectangle){{290.0, outputs_y(i)}, {0.0, OUTPUTS_TEXT_H}}, in_use ? "in use" : ((slot > 0) ? "connected" : "not connected"));

        for (int b = 0; (b < 3) && !dragged; b++) {
            if (output_button_there(i, kButton[b].which)) {
                draw_button(mainArea, output_button(i, kButton[b].which), kButton[b].name, (tRgb){0.30, 0.30, 0.33});
                tip(draw_button_bounds(output_button(i, kButton[b].which)), "BUTTON", kButton[b].name);
            }
        }
    }
}

static bool outputs_click(double x, double y, tGbEditRequest * request) {
    for (int i = 0; i < gOutputs.list.count; i++) {
        for (tGbEdit which = eGbEditOutputUp; which <= eGbEditOutputForget; which = (tGbEdit)(which + 1)) {
            if (output_button_there(i, which) && hit(draw_button_bounds(output_button(i, which)), x, y)) {
                request->which      = which;
                request->normalized = (double)i;
                return true;
            }
        }
    }

    for (int i = 0; (i < gOutputs.list.count) && (gOutputs.list.count > 1); i++) {
        if (hit(output_row(i), x, y)) {
            gOutputDrag.held       = true;
            gOutputDrag.statusSlot = gStatusSlot;
            gOutputDrag.grabbed    = y;
            gOutputDrag.y          = y;
            snprintf(gOutputDrag.uid, sizeof(gOutputDrag.uid), "%s", gOutputs.list.entry[i].uid);
            break;
        }
    }

    return false;
}

static void draw_tip(void) {
    if (!gContextMenu.active && !alert_dialog_active()) {
        tooltip_draw(GB_CANVAS_W, GB_CANVAS_H, 0.0);
    }
}

void gb_draw_frame(int pixelWidth, int pixelHeight) {
    tGbStatus * status = gb_status(gStatusSlot);
    char        buffer[192];

    if ((pixelWidth <= 0) || (pixelHeight <= 0)) {
        return;
    }
    render_backend_set_surface(pixelWidth, pixelHeight);
    set_render_width(pixelWidth);
    set_render_height(pixelHeight);

    // The logical canvas is fixed, so the panel is the same shape whatever size the host makes the
    // window - the whole layout simply scales. G2Alike maps onto a 1280 unit canvas because that is
    // the width its patch area was designed at; this panel has its own, much smaller, one.
    gGlobalGuiScale = (double)pixelWidth / GB_CANVAS_W;
    tooltip_begin(gPointed, gMouse, monotonic_seconds());
    show_clock_answer();

    render_backend_clear((tRgb)RGB_BACKGROUND_GREY);

    if (!gFontReady) {
        render_backend_flush();
        return;
    }
    // ---- header ----
    set_rgb_colour((tRgb){0.95, 0.95, 0.97});
    render_text(mainArea, (tRectangle){{20.0, GB_MENU_BAR_H + 18.0}, {0.0, 20.0}}, "GenBridge");

    if (!gInstrument && gAlign.aligning) {
        set_rgb_colour((gAlign.status.state == eGbAlignAligned) ? (tRgb){0.45, 0.75, 0.50}
                       : (tRgb){0.72, 0.72, 0.74});
        snprintf(buffer, sizeof(buffer), "%s", "aligning a recording - captures nothing, passes this track through");
    } else if (gAlign.playing) {
        bool going = (status != NULL) && atomic_load(&status->active) && !gAlign.bypassed && !atomic_load(&status->offlineRender);

        set_rgb_colour(going ? (tRgb){0.45, 0.75, 0.50}
                                                        : (tRgb){0.85, 0.60, 0.25});

        if (going) {
            snprintf(buffer, sizeof(buffer), "playing this track out of %s", status->deviceName);
        } else if (gAlign.bypassed) {
            snprintf(buffer, sizeof(buffer), "%s", "bypassed - the host plays this track itself");
        } else if ((status != NULL) && atomic_load(&status->offlineRender)) {
            snprintf(buffer, sizeof(buffer), "%s", "the host is exporting - passing this track through");
        } else if ((status != NULL) && (atomic_load(&status->waitingForDevice) != 0)) {
            snprintf(buffer, sizeof(buffer), "waiting for %s - the host plays this track itself", status->waitingName);
        } else {
            snprintf(buffer, sizeof(buffer), "%s - until then the host plays this track itself",
                     ((gOutputs.list.count > 0) && !any_output_connected()) ? "none of the devices below is connected"
                     : ((gb_device_slot(gDevice) > 0) ? "opening the device" : "choose a Device"));
        }
    } else if (gSource >= 0.5) {
        // notes §16
        if (status == NULL) {
            // NOT AN ANSWER, so it does not claim one. Without a status slot the panel knows nothing
            // about what the processor is receiving, and saying "audio from the host" here would be
            // a guess dressed as a report.
            set_rgb_colour((tRgb){0.72, 0.72, 0.74});
            snprintf(buffer, sizeof(buffer), "%s", "external instrument - waiting for the processor");
        } else if (atomic_load(&status->hostInputPresent) == 0) {
            set_rgb_colour((tRgb){0.85, 0.60, 0.25});
            snprintf(buffer, sizeof(buffer), "%s",
                     "external instrument - NO AUDIO from the host: check the side-chain routing");
        } else {
            set_rgb_colour((tRgb){0.45, 0.75, 0.50});
            snprintf(buffer, sizeof(buffer), "%s",
                     "external instrument - audio from the host, latency measured");
        }
    } else if ((status != NULL) && atomic_load(&status->offlineRender)) {
        // AHEAD OF "capturing", because during an offline render it is still nominally capturing
        // and that is precisely the misleading thing to show. A bounce faster than realtime drains
        // the ring - the device cannot be hurried - so the render is silent whatever else is true.
        set_rgb_colour((tRgb){0.85, 0.60, 0.25});
        snprintf(buffer, sizeof(buffer), "%s", "host is rendering offline - bounce in real time");
    } else if ((status != NULL) && atomic_load(&status->active)) {
        set_rgb_colour((tRgb){0.45, 0.75, 0.50});
        snprintf(buffer, sizeof(buffer), "capturing %s", status->deviceName);
    } else if ((status != NULL) && (atomic_load(&status->waitingForDevice) != 0)) {
        // NAMED, not just "no device". The whole point of the wait is that the plug-in knows exactly
        // what it is waiting for, and a user who sees the name knows what to plug in.
        set_rgb_colour((tRgb){0.85, 0.60, 0.25});
        snprintf(buffer, sizeof(buffer), "waiting for %s", status->waitingName);
    } else {
        // Amber rather than grey: a plug-in that has failed to open a device looks exactly like one
        // whose device happens to be silent, and the two want very different responses.
        set_rgb_colour((tRgb){0.85, 0.60, 0.25});
        snprintf(buffer, sizeof(buffer), "%s",
                 (status == NULL) ? "no device selected"
                 : ((atomic_load(&status->deviceRate) > 0)
                    ? "not capturing - device unavailable"
                    : "no device selected"));
    }
    render_text(mainArea, (tRectangle){{20.0, GB_MENU_BAR_H + 38.0}, {0.0, 11.0}}, buffer);

    // notes §17
    if (gInstrument) {
        stepper_row(eRowSource, "Source",
                    (gSource < 0.5) ? "Audio device" : "Host input (external instrument)");
    } else {
        stepper_row(eRowSource, "Role", gAlign.aligning ? "Align a recording"
                    : (gAlign.playing ? "Play out of a device" : "Capture a device"));
    }

    if ((status != NULL) && (atomic_load(&status->waitingForDevice) != 0)) {
        snprintf(buffer, sizeof(buffer), "%s", status->waitingName);
    } else {
        gb_device_name(gAlign.playing, gb_device_slot(gDevice), buffer, sizeof(buffer));
    }
    stepper_row(eRowDevice, "Device", buffer);

    {
        int asked  = (int)gGbRates[(int)(gRate * (double)(gGbRateCount - 1) + 0.5)];
        int actual = (status != NULL) ? atomic_load(&status->deviceRate) : 0;

        int host   = (status != NULL) ? atomic_load(&status->hostRate) : 0;
        int length = snprintf(buffer, sizeof(buffer), "%d Hz", asked);

        if ((actual > 0) && (actual != asked)) {                         // notes §18, as the Buffer
            length += snprintf(buffer + length, sizeof(buffer) - (size_t)length, "  (%s %d)", atomic_load(&status->deviceShared) ? "shared - device at" : "device gave", actual);
        }

        if ((actual > 0) && (host > 0)) {                                // notes §33
            if (actual == host) {
                snprintf(buffer + length, sizeof(buffer) - (size_t)length, "%s", "  -  resampled only to match clocks");
            } else {
                snprintf(buffer + length, sizeof(buffer) - (size_t)length, "  -  resampled %s %d", gAlign.playing ? "from" : "to", host);
            }
        }
    }
    stepper_row(eRowRate, "Rate", buffer);

    // notes §18
    {
        int asked  = gGbFrames[(int)(gFrames * (double)(gGbFrameCount - 1) + 0.5)];
        int actual = (status != NULL) ? atomic_load(&status->deviceFrames) : 0;

        int shared = (status != NULL) ? atomic_load(&status->deviceShared) : 0;

        if ((actual > 0) && (actual != asked) && shared) {
            // notes §19
            snprintf(buffer, sizeof(buffer), "%d samples  (shared - device at %d)", asked, actual);
        } else if ((actual > 0) && (actual != asked)) {
            snprintf(buffer, sizeof(buffer), "%d samples  (device gave %d)", asked, actual);
        } else {
            snprintf(buffer, sizeof(buffer), "%d samples", asked);
        }
    }
    stepper_row(eRowFrames, "Buffer", buffer);

    stepper_row(eRowMode, "Mode", (gMode < 0.5) ? "Mono" : "Stereo");

    // Shown as the channel numbers a person would read off the back of the interface, so 1-based -
    // and as a pair when in stereo, because "channel 3" meaning "3 and 4" is exactly the sort of
    // thing that gets a take recorded off the wrong output.
    int first = (int)(gFirst * (double)(GB_MAX_FIRST_CHANNEL - 1) + 0.5);

    if (gMode < 0.5) {
        snprintf(buffer, sizeof(buffer), "%d", first + 1);
    } else {
        snprintf(buffer, sizeof(buffer), "%d - %d", first + 1, first + 2);
    }
    stepper_row(eRowFirstChannel, gAlign.playing ? "Output" : "Input", buffer);

    // The instrument's own row, and the measurement it enables.
    if (gInstrument) {
        if ((status != NULL) && (atomic_load(&status->waitingForMidi) != 0)) {
            snprintf(buffer, sizeof(buffer), "waiting for %s", status->waitingMidiName);
        } else {
            gb_midi_destination_name((int)(gMidiDest * (double)(GB_MIDI_MAX_DEST - 1) + 0.5),
                                     buffer, sizeof(buffer));
        }
        stepper_row(eRowMidiDest, "MIDI Out", buffer);

        int channel = (int)(gMidiChan * (double)(GB_CHANNEL_SLOTS - 1) + 0.5);

        if (channel <= 0) {
            snprintf(buffer, sizeof(buffer), "%s", "Source (as the DAW sends)");
        } else {
            snprintf(buffer, sizeof(buffer), "%d", channel);
        }
        stepper_row(eRowMidiChannel, "Channel", buffer);
    }

    // ---- trim ----
    if (gInstrument) {
        label(20.0, measure_y() + 4.0, "Latency");

        draw_button(mainArea, measure_button(), MEASURE_LABEL, (tRgb){0.30, 0.42, 0.55});

        {
            static const char *const kNoteArrow[4] = {"<<", "<", ">", ">>"};

            char                     note[8];
            int                      value         = (int)((gTestNote * 127.0) + 0.5);
            tRectangle               valueBox      = note_value_box();

            for (int slot = 0; slot < 4; slot++) {
                draw_button(mainArea, note_arrow(slot), kNoteArrow[slot], (tRgb){0.30, 0.30, 0.33});
            }

            note_name(value, note, sizeof(note));
            set_rgb_colour((tRgb){0.92, 0.92, 0.94});

            // eNoCache: the width of a formatted buffer, and the cache is keyed on the pointer.
            double                   noteW         = get_text_width(note, 11.0, eNoCache);

            render_text(mainArea,
                        (tRectangle){{valueBox.coord.x + ((valueBox.size.w - noteW) / 2.0),
                                      measure_y() + 5.0}, {0.0, 11.0}
                        }, note);
        }

        int measured    = (status != NULL) ? atomic_load(&status->measuredSamples) : 0;
        int rate        = (status != NULL) ? atomic_load(&status->deviceRate) : 48000;

        if (rate <= 0) {
            rate = 48000;
        }
        int failed      = (status != NULL) ? atomic_load(&status->measureFailed) : 0;
        int ranEmpty    = (status != NULL) ? atomic_load(&status->measureRanEmpty) : 0;

        int compensated = (status != NULL) ? atomic_load(&status->measureCompensated) : 0;

        if (failed) {
            snprintf(buffer, sizeof(buffer), "%s", "measurement failed - try again");
            set_rgb_colour((tRgb){0.85, 0.60, 0.25});
        } else if (compensated) {
            // gbMeasure notes §21 - a result, not a failure: the device lines its own audio up
            snprintf(buffer, sizeof(buffer), "%s", "0 ms - device compensates");
            set_rgb_colour((tRgb){0.45, 0.75, 0.50});
        } else if (measured > 0) {
            // notes §20
            int    low   = (status != NULL) ? atomic_load(&status->measuredLow) : 0;
            int    high  = (status != NULL) ? atomic_load(&status->measuredHigh) : 0;
            int    trips = (status != NULL) ? atomic_load(&status->measuredTrips) : 0;
            double perMs = (double)rate / 1000.0;

            if ((trips > 0) && (high > low)) {
                snprintf(buffer, sizeof(buffer), "%.1f ms  (%d trips, %.1f - %.1f)",
                         (double)measured / perMs, trips, (double)low / perMs, (double)high / perMs);
            } else {
                snprintf(buffer, sizeof(buffer), "%d smp (%.1f ms) measured", measured,
                         (double)measured / perMs);
            }
            set_rgb_colour((tRgb){0.72, 0.72, 0.74});
        } else if (ranEmpty) {
            // RAN, AND CAME BACK WITH NOTHING. Indistinguishable from "never measured" until now,
            // which is exactly the wrong thing to show: one is a starting state and the other is a
            // result that needs acting on.
            snprintf(buffer, sizeof(buffer), "%s", "onset too early - see log");
            set_rgb_colour((tRgb){0.85, 0.60, 0.25});
        } else {
            snprintf(buffer, sizeof(buffer), "%s", "not measured");
            set_rgb_colour((tRgb){0.72, 0.72, 0.74});
        }
        tRectangle               bounds        = measure_bounds();

        render_text(mainArea,
                    (tRectangle){{bounds.coord.x + bounds.size.w + 14.0, measure_y() + 5.0},
                                 {0.0, 11.0}
                    }, buffer);

        tip_row(measure_y(), BUTTON_H + 4.0, "Latency");
        tip(measure_bounds(), "BUTTON", MEASURE_LABEL);
        tip_arrows(note_arrow(0), note_arrow(3), "Test note");

        // notes §21
        label(20.0, offset_y() + 4.0, "In use");

        static const char *const kArrow[4]     = {"<<", "<", ">", ">>"};

        for (int slot = 0; slot < 4; slot++) {
            draw_button(mainArea, offset_arrow(slot), kArrow[slot], (tRgb){0.30, 0.30, 0.33});
        }

        double                   offsetMs      = GB_OFFSET_MIN_MS + (gOffset * (GB_OFFSET_MAX_MS - GB_OFFSET_MIN_MS));
        tRectangle               valueBox      = offset_value_box();

        snprintf(buffer, sizeof(buffer), "%+.1f ms", offsetMs);
        set_rgb_colour((tRgb){0.92, 0.92, 0.94});

        // CENTRED, and measured WITHOUT the cache. get_text_width's cache is keyed on the string's
        // POINTER, and this is a reused stack buffer - a cached width would be whatever was last
        // formatted into it. eNoCache is the only correct answer for a formatted string.
        double                   textW         = get_text_width(buffer, 11.0, eNoCache);

        render_text(mainArea,
                    (tRectangle){{valueBox.coord.x + ((valueBox.size.w - textW) / 2.0),
                                  offset_y() + 6.0}, {0.0, 11.0}
                    }, buffer);

        // WHICH WAY IT MOVES THE RECORDING, spelled out. "+8 ms" tells nobody whether their part
        // will end up earlier or later, and getting it backwards doubles the error instead of
        // removing it.
        set_rgb_colour((tRgb)GB_CAPTION_GREY);

        // gbBridge notes §70 - a correction carried over from another buffer size is an estimate
        int                      estimatedFrom = ((status != NULL) && (atomic_load(&status->measureEstimated) != 0))
                            ? atomic_load(&status->measuredAtFrames) : -1;

        if (estimatedFrom >= 0) {
            if (estimatedFrom > 0) {
                snprintf(buffer, sizeof(buffer), "est. from %d - re-measure", estimatedFrom);
            } else {
                snprintf(buffer, sizeof(buffer), "%s", "estimate - re-measure");
            }
            set_rgb_colour((tRgb){0.95, 0.70, 0.25});
        } else if (offsetMs > 0.05) {
            snprintf(buffer, sizeof(buffer), "%s", "recording pulled earlier");
        } else if (offsetMs < -0.05) {
            snprintf(buffer, sizeof(buffer), "%s", "recording pushed later");
        } else if ((status != NULL) && atomic_load(&status->measureCompensated)) {
            snprintf(buffer, sizeof(buffer), "%s", "none needed - the device compensates");
        } else {
            // Zero here now means NOTHING is being corrected, which after a measurement would be a
            // fault rather than a default - so it points at the measurement instead of offering
            // the old "nudge me if takes sound late" advice.
            snprintf(buffer, sizeof(buffer), "%s", "no correction - measure, or set by ear");
        }
        render_text(mainArea, (tRectangle){{270.0, offset_y() + 6.0}, {0.0, 11.0}}, buffer);
        tip_row(offset_y(), 20.0, "In use");
        tip_arrows(offset_arrow(0), offset_arrow(3), "Correction");
    }

    if (!gInstrument) {
        draw_effect_latency_row(buffer, sizeof(buffer));
    }
    draw_trim();

    // ---- meters ----
    draw_meter(status);

    // An aligning instance runs no bridge, so its figures would describe nothing
    if (!gInstrument && gAlign.aligning) {
        draw_tip();
        render_menu_bar(gMenuBar, menu_bar_rect());
        update_menu_bar_hover(gMenuBar, menu_bar_rect());
        update_context_menu_hover();
        render_context_menu();
        render_alert_dialog();
        render_backend_flush();
        return;
    }
    // notes §22
    int          rate         = (status != NULL) ? atomic_load(&status->hostRate) : 0;      // the figures are in the host's samples

    if (rate <= 0) {
        rate = 48000;
    }
    double       perMs        = (double)rate / 1000.0;

    int          ring         = (status != NULL) ? atomic_load(&status->ringSamples) : 0;
    int          device       = (status != NULL) ? atomic_load(&status->deviceSamples) : 0;
    int          filter       = (status != NULL) ? atomic_load(&status->filterSamples) : 0;
    int          hw           = (status != NULL) ? atomic_load(&status->measuredSamples) : 0;
    int          off          = (status != NULL) ? atomic_load(&status->offsetSamples) : 0;
    int          total        = (status != NULL) ? atomic_load(&status->latencySamples) : 0;

    // Four columns across the panel, so a figure that grows a digit does not shove its neighbours.
    const double kCol[4]      = {20.0, 145.0, 270.0, 395.0};

    double       y            = telemetry_y();

    snprintf(buffer, sizeof(buffer), "%d", ring);
    stat(kCol[0], y, "ring", buffer);

    // notes §30 - the buffer and what the driver adds on top, which does not move with it
    int          deviceBuffer = (status != NULL) ? atomic_load(&status->deviceBufferSamples) : 0;

    if ((deviceBuffer > 0) && (deviceBuffer < device)) {
        snprintf(buffer, sizeof(buffer), "%d (%d+%d)", device, deviceBuffer, device - deviceBuffer);
    } else {
        snprintf(buffer, sizeof(buffer), "%d", device);
    }
    stat(kCol[1], y, "device", buffer);

    snprintf(buffer, sizeof(buffer), "%d", filter);
    stat(kCol[3], y, "filter", buffer);   // the fourth column, so device's two parts have room

    if (gInstrument) {
        y += 16.0;

        // notes §23
        snprintf(buffer, sizeof(buffer), "%d (%.1f ms)", hw, (double)hw / perMs);
        stat(kCol[0], y, "measured", buffer);

        snprintf(buffer, sizeof(buffer), "%+d (%+.1f ms)", off, (double)off / perMs);
        stat(kCol[2], y, "in use", buffer);
    }
    y += 20.0;

    // Hand-rolled rather than stat(), because its value spans two columns - but it is the same
    // caption, so it takes the same colour.
    set_rgb_colour((tRgb)GB_CAPTION_GREY);
    render_text(mainArea, (tRectangle){{kCol[0], y}, {0.0, 12.0}}, "reported");

    set_rgb_colour((tRgb){0.88, 0.88, 0.91});
    snprintf(buffer, sizeof(buffer), "%d smp", total);
    render_text(mainArea, (tRectangle){{kCol[0] + STAT_VALUE_DX, y}, {0.0, 12.0}}, buffer);

    snprintf(buffer, sizeof(buffer), "%.1f ms", (double)total / perMs);
    render_text(mainArea, (tRectangle){{kCol[1] + STAT_VALUE_DX, y}, {0.0, 12.0}}, buffer);
    tip((tRectangle){{kCol[0], y - 2.0}, {250.0, 16.0}}, "FIGURE", "reported");

    y += 20.0;

    // notes §24
    {
        double setpoint    = (status != NULL) ? atomic_load(&status->setpointFrames) : 0.0;
        double recommended = (status != NULL) ? atomic_load(&status->recommendedFrames) : 0.0;

        if ((recommended > 0.0) && ((setpoint + 1.0) < recommended)) {
            snprintf(buffer, sizeof(buffer), "%.0f/%.0f (rec %.0f)",
                     (status != NULL) ? atomic_load(&status->fillFrames) : 0.0, setpoint, recommended);
        } else {
            snprintf(buffer, sizeof(buffer), "%.0f/%.0f",
                     (status != NULL) ? atomic_load(&status->fillFrames) : 0.0, setpoint);
        }
    }
    stat(kCol[0], y, "fill", buffer);

    snprintf(buffer, sizeof(buffer), "%+.2f", (status != NULL) ? atomic_load(&status->driftPpm) : 0.0);
    stat(kCol[1], y, "drift", buffer);

    snprintf(buffer, sizeof(buffer), "%d", (status != NULL) ? atomic_load(&status->underruns) : 0);
    stat(kCol[2], y, "under", buffer);

    snprintf(buffer, sizeof(buffer), "%d", (status != NULL) ? atomic_load(&status->resyncs) : 0);
    stat(kCol[3], y, "resync", buffer);

    // notes §25
    if (gInstrument) {
        y += 20.0;

        snprintf(buffer, sizeof(buffer), "%d / %d",
                 (status != NULL) ? atomic_load(&status->eventsIn) : 0,
                 (status != NULL) ? atomic_load(&status->eventsOut) : 0);
        stat(kCol[0], y, "notes", buffer);
    }

    if (gAlign.playing) {
        draw_outputs(status);
    }
    // LAST, so it draws over everything - and the hover update goes here rather than in the click
    // path because the highlight has to follow the pointer while no button is down.
    draw_tip();
    render_menu_bar(gMenuBar, menu_bar_rect());
    update_menu_bar_hover(gMenuBar, menu_bar_rect());
    update_context_menu_hover();
    render_context_menu();
    render_alert_dialog();

    render_backend_flush();
}

// Stepping a normalised list parameter. Clamped rather than wrapped: an arrow that jumps from the
// last device back to the first looks like a glitch when the list is long.
static double step(double normalized, int count, int delta) {
    if (count <= 1) {
        return 0.0;
    }
    int index = (int)(normalized * (double)(count - 1) + 0.5) + delta;

    if (index < 0) {
        index = 0;
    } else if (index > (count - 1)) {
        index = count - 1;
    }
    return (double)index / (double)(count - 1);
}

static tTrimBar gTrimBar;

bool gb_draw_click(double x, double y, tGbEditRequest * request) {
    gOutputDrag.held = false;       // a release that never came
    struct {
        tGbEdit  which;
        double * value;
        int      count;
    } rows[] = {
        {eGbEditDevice,       &gDevice,                      0},    // handled separately, see below
        {eGbEditRate,         &gRate,     gGbRateCount        },
        {eGbEditFrames,       &gFrames,   gGbFrameCount       },
        {eGbEditMode,         &gMode,                        2},
        {eGbEditFirstChannel, &gFirst,    GB_MAX_FIRST_CHANNEL},
        {eGbEditMidiDest,     &gMidiDest, GB_MIDI_MAX_DEST    },
        {eGbEditMidiChannel,  &gMidiChan, GB_CHANNEL_SLOTS    },
    };

    request->which   = eGbEditNone;
    tooltip_pressed(true);     // a press hides the tip until the pointer moves off; no release is told of
    tooltip_pressed(false);

    // A dialog is modal: every click is its own while it is up
    if (alert_dialog_active()) {
        handle_alert_dialog_mouse_down((tCoord){x, y});
        handle_alert_dialog_click((tCoord){x, y});
        return false;
    }

    // THE MENU GETS FIRST REFUSAL, and a click anywhere while it is open belongs to it - either
    // choosing an item or dismissing it. Letting the click fall through to the rows underneath would
    // mean dismissing the menu and working a control in the same gesture.
    if (gContextMenu.active) {
        gMenuChoice = -1;
        handle_context_menu_click((tCoord){x, y});

        if ((gMenuChoice >= 0) && (gMenuFor != eGbEditNone)) {
            int     choice = gMenuChoice;
            tGbEdit which  = gMenuFor;

            gMenuChoice    = -1;
            gMenuFor       = eGbEditNone;
            request->which = which;

            switch (which) {
                case eGbEditDevice:
                    request->normalized = gb_device_normalized(choice);
                    break;

                case eGbEditRate:
                    request->normalized = (double)gMenuRate[choice] / (double)(gGbRateCount - 1);
                    break;

                case eGbEditFrames:
                    request->normalized = (double)choice / (double)(gGbFrameCount - 1);
                    break;

                case eGbEditMode:
                    request->normalized = (double)choice;       // 0 mono, 1 stereo
                    break;

                case eGbEditFirstChannel:
                    request->normalized = (double)choice / (double)(GB_MAX_FIRST_CHANNEL - 1);
                    break;

                case eGbEditMidiDest:
                    request->normalized = (double)choice / (double)(GB_MIDI_MAX_DEST - 1);
                    break;

                case eGbEditMidiChannel:
                    request->normalized = (double)choice / (double)(GB_CHANNEL_SLOTS - 1);
                    break;

                case eGbEditSource:
                    request->normalized = (double)choice;       // 0 device, 1 host input
                    break;

                case eGbEditRole:
                    request->normalized = (double)choice / 2.0; // capture, play out, align - gb_role_of()
                    break;

                default:
                    request->which      = eGbEditNone;
                    return false;
            }
            return true;
        }
        return false;
    }

    if (handle_menu_bar_click(gMenuBar, menu_bar_rect(), (tCoord){x, y})) {
        return false;
    }
    // The VALUE between the arrows opens a menu; the arrows themselves still step. Both reach the
    // same parameter, so nothing is lost either way - see the note on gMouse above for why both.
    {
        struct {
            tGbEdit which;
            tGbRow  row;
        }   menus[]  = {
            {gInstrument ? eGbEditSource : eGbEditRole, eRowSource      },
            {eGbEditDevice,                             eRowDevice      },
            {eGbEditRate,                               eRowRate        },
            {eGbEditFrames,                             eRowFrames      },
            {eGbEditMode,                               eRowMode        },
            {eGbEditFirstChannel,                       eRowFirstChannel},
            {eGbEditMidiDest,                           eRowMidiDest    },
            {eGbEditMidiChannel,                        eRowMidiChannel },
        };
        // notes §26
        int channels = gb_device_channels(gAlign.playing, gb_device_slot(gDevice));

        for (unsigned m = 0; m < (sizeof(menus) / sizeof(menus[0])); m++) {
            // A ROW THE HOST-INPUT MODE HAS GREYED DOES NOT ANSWER A CLICK. Drawing it dim and then
            // opening its menu anyway would be the worst of both: it says the control is inert and
            // then behaves as though it is not.
            if (  !row_live(menus[m].row) || (row_of(menus[m].row) >= row_count())
               || (row_of(menus[m].row) < 0)
               || !hit(row_value(row_of(menus[m].row)), x, y)) {
                continue;
            }
            int count = 0;

            switch (menus[m].which) {
                case eGbEditSource:
                    count = 2;
                    snprintf(gMenuLabels[0], sizeof(gMenuLabels[0]), "%s", "Audio device");
                    snprintf(gMenuLabels[1], sizeof(gMenuLabels[1]), "%s",
                             "Host input (external instrument)");
                    break;

                case eGbEditRole:
                    count = 3;
                    snprintf(gMenuLabels[0], sizeof(gMenuLabels[0]), "%s", "Capture a device");
                    snprintf(gMenuLabels[1], sizeof(gMenuLabels[1]), "%s", "Play out of a device");
                    snprintf(gMenuLabels[2], sizeof(gMenuLabels[2]), "%s", "Align a recording");
                    break;

                case eGbEditDevice:
                    count = gb_device_count(gAlign.playing);

                    for (int i = 0; (i < count) && (i < GB_MENU_MAX - 1); i++) {
                        gb_device_name(gAlign.playing, i, gMenuLabels[i], sizeof(gMenuLabels[i]));
                    }

                    break;

                case eGbEditRate:
                {
                    const tDeviceInfo * device = device_at(gAlign.playing, gb_device_slot(gDevice));

                    for (int i = 0; i < gGbRateCount; i++) {
                        if ((device == NULL) || device_offers_rate(device->id, gGbRates[i])) {
                            gMenuRate[count] = i;
                            snprintf(gMenuLabels[count++], sizeof(gMenuLabels[0]), "%.0f Hz", gGbRates[i]);
                        }
                    }
                }

                    break;

                case eGbEditFrames:
                    count = gGbFrameCount;

                    for (int i = 0; i < count; i++) {
                        snprintf(gMenuLabels[i], sizeof(gMenuLabels[i]), "%d samples", gGbFrames[i]);
                    }

                    break;

                case eGbEditMode:
                    // Stereo is not offered by a device that has one input to give.
                    count = (channels == 1) ? 1 : 2;
                    snprintf(gMenuLabels[0], sizeof(gMenuLabels[0]), "%s", "Mono");

                    if (count > 1) {
                        snprintf(gMenuLabels[1], sizeof(gMenuLabels[1]), "%s", "Stereo");
                    }
                    break;

                case eGbEditFirstChannel:
                {
                    int width = (gMode < 0.5) ? 1 : 2;

                    // notes §27
                    count = ((channels > 0) ? channels : GB_MAX_FIRST_CHANNEL) - width + 1;

                    if (count < 1) {
                        count = 1;
                    }

                    if (count > GB_MAX_FIRST_CHANNEL) {
                        count = GB_MAX_FIRST_CHANNEL;
                    }

                    for (int i = 0; i < count; i++) {
                        if (width == 1) {
                            snprintf(gMenuLabels[i], sizeof(gMenuLabels[i]), "%d", i + 1);
                        } else {
                            snprintf(gMenuLabels[i], sizeof(gMenuLabels[i]), "%d - %d", i + 1, i + 2);
                        }
                    }

                    break;
                }

                case eGbEditMidiDest:
                    count = GB_MIDI_MAX_DEST;

                    if (count > GB_MENU_MAX - 1) {
                        count = GB_MENU_MAX - 1;
                    }

                    for (int i = 0; i < count; i++) {
                        gb_midi_destination_name(i, gMenuLabels[i], sizeof(gMenuLabels[i]));
                    }

                    break;

                case eGbEditMidiChannel:
                    count = GB_CHANNEL_SLOTS;
                    snprintf(gMenuLabels[0], sizeof(gMenuLabels[0]), "%s", "Source (as the DAW sends)");

                    for (int i = 1; i < count; i++) {
                        snprintf(gMenuLabels[i], sizeof(gMenuLabels[i]), "%d", i);
                    }

                    break;

                default:
                    break;
            }

            if (count > 0) {
                gb_open_menu(menus[m].which, count, row_value(row_of(menus[m].row)));
            }
            return false;
        }
    }

    for (int row = 0; row < row_count(); row++) {
        int delta = 0;

        if (row_is_menu(row)) {
            continue;   // its whole width is the menu, handled above
        }

        if (hit(row_prev(row), x, y)) {
            delta = -1;
        } else if (hit(row_next(row), x, y)) {
            delta = 1;
        }

        if (delta == 0) {
            continue;
        }
        request->which = rows[row].which;

        if (rows[row].which == eGbEditDevice) {
            // Whole SLOTS, not a fraction of the device count - the scale has to match what the
            // processor will do with the value. Clamped to the devices that actually exist so the
            // arrows cannot walk into empty slots, which open nothing and sound like a fault.
            int slot  = gb_device_slot(gDevice) + delta;
            int limit = gb_device_count(gAlign.playing) - 1;

            if (slot < 0) {
                slot = 0;
            } else if (slot > limit) {
                slot = limit;
            }
            request->normalized = gb_device_normalized(slot);
        } else if (rows[row].which == eGbEditMode) {
            // notes §28
            int channels = gb_device_channels(gAlign.playing, gb_device_slot(gDevice));
            int wanted   = (int)((gMode < 0.5) ? 0 : 1) + delta;

            if (wanted < 0) {
                wanted = 0;
            } else if (wanted > 1) {
                wanted = 1;
            }

            if ((channels == 1) && (wanted > 0)) {
                wanted = 0;
            }
            request->normalized = (double)wanted;
        } else if (rows[row].which == eGbEditFirstChannel) {
            // Limited to what the SELECTED device has, and to what the current mode will take from
            // it: a stereo pair needs two channels, so the last usable start is one lower.
            int channels = gb_device_channels(gAlign.playing, gb_device_slot(gDevice));
            int width    = (gMode < 0.5) ? 1 : 2;
            int first    = (int)((gFirst * (double)(GB_MAX_FIRST_CHANNEL - 1)) + 0.5) + delta;
            int limit    = GB_MAX_FIRST_CHANNEL - 1;

            // A channel count of 0 means the cache could not say, so the fixed range stands rather
            // than the control seizing at channel 1 on a device it simply has not seen yet.
            if (channels > 0) {
                limit = channels - width;
            }

            if (limit < 0) {
                limit = 0;      // a mono-only device in stereo mode: channel 1 is all there is
            }

            if (first < 0) {
                first = 0;
            } else if (first > limit) {
                first = limit;
            }
            request->normalized = (double)first / (double)(GB_MAX_FIRST_CHANNEL - 1);
        } else {
            request->normalized = step(*rows[row].value, rows[row].count, delta);
        }
        return true;
    }

    if (gInstrument) {
        if (hit(measure_bounds(), x, y)) {
            request->which      = eGbEditMeasure;
            request->normalized = 1.0;          // a trigger; the plug-in acts on the rising edge
            return true;
        }

        for (int slot = 0; slot < 4; slot++) {
            if (!hit(draw_button_bounds(note_arrow(slot)), x, y)) {
                continue;
            }
            static const int kNoteStep[4] = {-12, -1, 1, 12};

            int              note         = (int)((gTestNote * 127.0) + 0.5) + kNoteStep[slot];

            // Clamped rather than wrapped, for the reason every other stepper here is: an arrow
            // that jumps from the top of a range to the bottom reads as a fault. An octave step
            // that would fall off the end lands ON the end, so C-2 is always one click away.
            note                = (note < 0) ? 0 : ((note > 127) ? 127 : note);

            request->which      = eGbEditTestNote;
            request->normalized = (double)note / 127.0;
            return true;
        }

        // notes §29
        for (int slot = 0; slot < 4; slot++) {
            if (!hit(offset_arrow(slot), x, y)) {
                continue;
            }
            static const double kStep[4] = {
                -GB_OFFSET_STEP_COARSE_MS, -GB_OFFSET_STEP_FINE_MS,
                GB_OFFSET_STEP_FINE_MS,    GB_OFFSET_STEP_COARSE_MS
            };

            double              ms       = GB_OFFSET_MIN_MS + (gOffset * (GB_OFFSET_MAX_MS - GB_OFFSET_MIN_MS));

            ms                 += kStep[slot];

            // SNAPPED TO THE FINE GRID, which is what makes a coarse step usable on a measured
            // figure: Measure dials in 11.83 ms, and without this every coarse click would carry
            // that .03 along for ever while the reading claimed a round number.
            ms                  = round(ms / GB_OFFSET_STEP_FINE_MS) * GB_OFFSET_STEP_FINE_MS;

            if (ms < GB_OFFSET_MIN_MS) {
                ms = GB_OFFSET_MIN_MS;
            } else if (ms > GB_OFFSET_MAX_MS) {
                ms = GB_OFFSET_MAX_MS;
            }
            request->which      = eGbEditOffset;
            request->normalized = (ms - GB_OFFSET_MIN_MS) / (GB_OFFSET_MAX_MS - GB_OFFSET_MIN_MS);
            return true;
        }
    }

    if (gAlign.playing && hit((tRectangle){{340.0, extra_y()}, {150.0, 20.0}}, x, y)) {
        request->which      = eGbEditPassOn;
        request->normalized = gAlign.passOn ? 0.0 : 1.0;
        return true;
    }

    if (gAlign.playing && outputs_click(x, y, request)) {
        return true;
    }

    if (!gInstrument && gAlign.aligning && hit(realign_bounds(), x, y)) {
        request->which      = eGbEditRealign;
        request->normalized = 1.0;
        return true;
    }

    if (!gInstrument && !gAlign.aligning && !gAlign.playing) {
        for (int slot = 0; slot < 4; slot++) {
            if (!hit(extra_arrow(slot), x, y)) {
                continue;
            }
            static const double kStep[4] = {
                -GB_EXTRA_STEP_COARSE_MS, -GB_EXTRA_STEP_FINE_MS,
                GB_EXTRA_STEP_FINE_MS,    GB_EXTRA_STEP_COARSE_MS
            };

            double              ms       = round((gAlign.extraLatency * GB_EXTRA_LATENCY_MAX_MS) + kStep[slot]);

            ms                  = (ms < 0.0) ? 0.0 : ((ms > GB_EXTRA_LATENCY_MAX_MS) ? GB_EXTRA_LATENCY_MAX_MS : ms);

            request->which      = eGbEditExtraLatency;
            request->normalized = ms / GB_EXTRA_LATENCY_MAX_MS;
            return true;
        }
    }
    if (hit(meter_readout(), x, y) && (gStatusSlot >= 0) && (gStatusSlot < GB_STATUS_SLOTS)) {
        gMeter[gStatusSlot].top = -120.0;
        return false;
    }
    tRectangle track = trim_track();

    if (hit((tRectangle){{track.coord.x - 6.0, track.coord.y - 2.0}, {track.size.w + 12.0, track.size.h + 4.0}}, x, y)) {
        request->which      = eGbEditTrim;
        request->normalized = trim_bar_press(&gTrimBar, 1, track.coord.y + track.size.h, -track.size.h, y, monotonic_seconds());   // from the bottom up
        return true;
    }
    return false;
}

bool gb_draw_drag(double x, double y, tGbEditRequest * request) {
    (void)x;             // everything that is dragged moves up and down
    gOutputDrag.y       = y;
    request->which      = eGbEditTrim;
    request->normalized = trim_bar_at(&gTrimBar, y);
    return gTrimBar.held && !gOutputDrag.held;
}

bool gb_draw_holding(void) {
    return gOutputDrag.held;
}

bool gb_draw_release(tGbEditRequest * request) {
    int  from = 0, by = 0;
    bool moved = output_dragged(&from, &by) && (by != 0);

    gOutputDrag.held    = false;
    request->which      = eGbEditOutputMove;
    request->normalized = (double)from;
    request->by         = by;
    return moved;
}
