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

// gbOutputs.c without a device in sight, and the Trim bar. tools/do-vst3host builds it and runs it.

#include <stdio.h>
#include <string.h>

#include "gbOutputs.h"
#include "../poc/trimBar.h"

static int gFailed = 0;

static void check(const char * what, bool ok) {
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    gFailed += ok ? 0 : 1;
}

static tDeviceInfo device(const char * uid, const char * name, uint32_t outputs) {
    tDeviceInfo d;

    memset(&d, 0, sizeof(d));
    snprintf(d.uid, sizeof(d.uid), "%s", uid);
    snprintf(d.name, sizeof(d.name), "%s", name);
    d.outputChannels = outputs;
    return d;
}

static bool order(const tGbOutputs * list, const char * uids) {
    char text[512] = "";

    for (int i = 0; i < list->count; i++) {
        strncat(text, list->entry[i].uid, sizeof(text) - strlen(text) - 1);
    }

    return strcmp(text, uids) == 0;
}

int main(void) {
    tGbOutputs          list;
    const tDeviceInfo * best   = NULL;
    tDeviceInfo         all[3] = {device("A", "Card", 2), device("B", "Speakers", 2), device("M", "Microphone", 0)};

    memset(&list, 0, sizeof(list));
    check("nothing in it: nothing found", gb_outputs_best(&list, all, 3, &best) == -1);
    gb_outputs_prefer(&list, "B", "Speakers", all, 3);
    gb_outputs_prefer(&list, "A", "Card", all, 3);
    check("the one chosen last is first", order(&list, "AB"));
    check("and is the one used", (gb_outputs_best(&list, all, 3, &best) == 0) && (best == &all[0]));
    check("with it away, the next", (gb_outputs_best(&list, &all[1], 2, &best) == 1) && (best == &all[1]));
    gb_outputs_prefer(&list, "B", "Speakers", &all[1], 2);
    check("choosing one leaves an absent one above it", order(&list, "AB"));
    gb_outputs_prefer(&list, "B", "Speakers", all, 3);
    check("and goes above it when it is connected", order(&list, "BA"));
    check("moved down", gb_outputs_move(&list, 0, 1) && order(&list, "AB"));
    check("not past the end", !gb_outputs_move(&list, 1, 1) && !gb_outputs_move(&list, 0, -1) && order(&list, "AB"));
    (void)gb_outputs_add(&list, "M", "Microphone");
    check("one with no outputs is never used", gb_outputs_best(&list, &all[2], 1, &best) == -1);

    tDeviceInfo moved  = device("A2", "card", 2);

    check("found by name under a new UID", gb_outputs_best(&list, &moved, 1, &best) == 0);
    gb_outputs_refresh(&list, &moved, 1);
    check("which it then takes", order(&list, "A2BM"));

    char        text[GB_OUTPUTS_TEXT];
    tGbOutputs  back;

    memset(&back, 0, sizeof(back));
    (void)gb_outputs_write(&list, "", text, sizeof(text));

    for (char * at = text; *at != '\0'; at += strcspn(at, "\n") + 1) {
        gb_outputs_read_line(&back, at, strcspn(at, "\n"));
    }

    check("the same after writing and reading", memcmp(&back, &list, sizeof(list)) == 0);

    for (int i = 0; i < (GB_OUTPUTS_MAX + 3); i++) {
        char uid[8];

        snprintf(uid, sizeof(uid), "u%d", i);
        gb_outputs_prefer(&list, uid, uid, &moved, 1);
    }

    check("full: the one chosen last is still taken", (list.count == GB_OUTPUTS_MAX) && (gb_outputs_find(&list, "u10") >= 0));
    check("forgotten", gb_outputs_forget(&list, 0) && !gb_outputs_forget(&list, GB_OUTPUTS_MAX) && (list.count == (GB_OUTPUTS_MAX - 1)));

    tTrimBar bar = {0};
    double   off = trim_unity() + 0.01;

    check("a press sets the level where it lands, near 0 dB too", fabs(trim_bar_press(&bar, 1, 0.0, 1000.0, off * 1000.0, 10.0) - off) < 1.0e-9);
    check("a drag goes on past the end", (trim_bar_at(&bar, 1200.0) == 1.0) && (trim_bar_at(&bar, -5.0) == 0.0) && bar.held);
    check("a second press soon after is 0 dB, and is not dragged", (trim_bar_press(&bar, 1, 0.0, 1000.0, off * 1000.0, 10.3) == trim_unity()) && !bar.held);
    check("a third is an ordinary press", trim_bar_press(&bar, 1, 0.0, 1000.0, 200.0, 10.5) == 0.2);
    check("one on the other bar, or later, is not a double", (trim_bar_press(&bar, 2, 0.0, 1000.0, 200.0, 10.6) == 0.2) && (trim_bar_press(&bar, 2, 0.0, 1000.0, 200.0, 11.1) == 0.2));
    printf("%d failed\n", gFailed);
    return (gFailed == 0) ? 0 : 1;
}
