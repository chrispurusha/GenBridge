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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#if defined (__linux__)
#include "prefs.h"
#else
#include <CoreFoundation/CoreFoundation.h>
#endif

#include "gbOutputs.h"

int gb_outputs_find(const tGbOutputs * list, const char * uid) {
    for (int i = 0; (uid != NULL) && (i < list->count); i++) {
        if (strcmp(list->entry[i].uid, uid) == 0) {
            return i;
        }
    }

    return -1;
}

const tDeviceInfo * gb_outputs_device(const tGbOutput * output, const tDeviceInfo * all, uint32_t count) {
    for (int byName = 0; byName <= 1; byName++) {
        for (uint32_t i = 0; i < count; i++) {
            bool same = byName ? ((output->name[0] != '\0') && (strcasecmp(output->name, all[i].name) == 0)) : (strcmp(output->uid, all[i].uid) == 0);

            if (same && (all[i].outputChannels > 0)) {
                return &all[i];
            }
        }
    }

    return NULL;
}

int gb_outputs_best(const tGbOutputs * list, const tDeviceInfo * all, uint32_t count, const tDeviceInfo ** device) {
    for (int i = 0; i < list->count; i++) {
        const tDeviceInfo * found = gb_outputs_device(&list->entry[i], all, count);

        if (found != NULL) {
            *device = found;
            return i;
        }
    }

    *device = NULL;
    return -1;
}

bool gb_outputs_forget(tGbOutputs * list, int i) {
    if ((i < 0) || (i >= list->count)) {
        return false;
    }
    list->count--;
    memmove(&list->entry[i], &list->entry[i + 1], sizeof(tGbOutput) * (size_t)(list->count - i));
    return true;
}

static tGbOutput output_of(const char * uid, const char * name) {
    tGbOutput o;

    memset(&o, 0, sizeof(o));
    snprintf(o.uid, sizeof(o.uid), "%s", uid);
    snprintf(o.name, sizeof(o.name), "%s", name);

    for (char * c = o.name; *c != '\0'; c++) {   // the text is lines
        *c = ((*c == '\n') || (*c == '\t')) ? ' ' : *c;
    }

    return o;
}

void gb_outputs_refresh(tGbOutputs * list, const tDeviceInfo * all, uint32_t count) {
    for (int i = 0; i < list->count; i++) {
        const tDeviceInfo * found = gb_outputs_device(&list->entry[i], all, count);

        if ((found != NULL) && (strcmp(found->uid, list->entry[i].uid) != 0) && (gb_outputs_find(list, found->uid) >= 0)) {
            (void)gb_outputs_forget(list, i--);   // it came back under a new UID and was chosen as that
        } else if (found != NULL) {
            list->entry[i] = output_of(found->uid, found->name);
        }
    }
}

static void put_at(tGbOutputs * list, int i, const tGbOutput * output) {   // the least preferred goes when there is no room
    if (list->count == GB_OUTPUTS_MAX) {
        list->count--;
    }
    i              = (i > list->count) ? list->count : i;
    memmove(&list->entry[i + 1], &list->entry[i], sizeof(tGbOutput) * (size_t)(list->count - i));
    list->entry[i] = *output;
    list->count++;
}

void gb_outputs_prefer(tGbOutputs * list, const char * uid, const char * name, const tDeviceInfo * all, uint32_t count) {
    tGbOutput o  = output_of(uid, name);
    int       at = 0;

    (void)gb_outputs_forget(list, gb_outputs_find(list, uid));

    while ((at < list->count) && (gb_outputs_device(&list->entry[at], all, count) == NULL)) {   // one that is away keeps its place above
        at++;
    }
    put_at(list, at, &o);
}

bool gb_outputs_add(tGbOutputs * list, const char * uid, const char * name) {
    tGbOutput o = output_of(uid, name);

    if ((uid[0] == '\0') || (list->count >= GB_OUTPUTS_MAX) || (gb_outputs_find(list, uid) >= 0)) {
        return false;
    }
    put_at(list, list->count, &o);
    return true;
}

bool gb_outputs_move(tGbOutputs * list, int i, int by) {
    int       to = i + by;

    if ((i < 0) || (i >= list->count) || (to < 0) || (to >= list->count)) {
        return false;
    }
    tGbOutput o  = list->entry[i];

    (void)gb_outputs_forget(list, i);
    put_at(list, to, &o);
    return true;
}

// ---- as text: notes §3 ----

size_t gb_outputs_write(const tGbOutputs * list, const char * key, char * out, size_t len) {
    size_t n = 0;

    out[0] = '\0';

    for (int i = 0; i < list->count; i++) {
        int wrote = snprintf(out + n, len - n, "%s%s\t%s\n", key, list->entry[i].uid, list->entry[i].name);

        if ((wrote < 0) || ((size_t)wrote >= (len - n))) {
            out[n] = '\0';
            break;
        }
        n += (size_t)wrote;
    }

    return n;
}

void gb_outputs_read_line(tGbOutputs * list, const char * line, size_t len) {
    const char * tab = (const char *)memchr(line, '\t', len);
    char         uid[DEVICE_UID_LEN], name[DEVICE_NAME_LEN];

    if (tab == NULL) {
        return;
    }
    snprintf(uid, sizeof(uid), "%.*s", (int)(tab - line), line);
    snprintf(name, sizeof(name), "%.*s", (int)(len - (size_t)(tab - line) - 1), tab + 1);
    (void)gb_outputs_add(list, uid, name);
}

static void read_all(tGbOutputs * list, const char * text) {
    while (*text != '\0') {
        size_t n = strcspn(text, "\n");

        gb_outputs_read_line(list, text, n);
        text += n + ((text[n] == '\n') ? 1 : 0);
    }
}

#if defined (__linux__)

void gb_outputs_load(tGbOutputs * list) {   // a setting is one line there, so each entry has its own
    memset(list, 0, sizeof(*list));
    prefs_init("GenBridge");

    for (int i = 0; i < GB_OUTPUTS_MAX; i++) {
        char key[24], line[DEVICE_UID_LEN + DEVICE_NAME_LEN + 8];

        snprintf(key, sizeof(key), "output%d", i + 1);
        snprintf(line, sizeof(line), "%s", prefs_get_string(key, ""));
        read_all(list, line);
    }
}

void gb_outputs_save(const tGbOutputs * list) {
    prefs_init("GenBridge");

    for (int i = 0; i < GB_OUTPUTS_MAX; i++) {
        char key[24], line[DEVICE_UID_LEN + DEVICE_NAME_LEN + 8] = "";

        snprintf(key, sizeof(key), "output%d", i + 1);

        if (i < list->count) {
            snprintf(line, sizeof(line), "%s\t%s", list->entry[i].uid, list->entry[i].name);
        }
        prefs_set_string(key, line);
    }
}

#else
#define PREFS_APP        prefs_app()
#define PREFS_OUTPUTS    CFSTR("outputs")

static CFStringRef prefs_app(void) {   // gbPlugin.c's store, which any host's sandbox lets us write; a test has its own
    return (getenv("GENBRIDGE_TEST") != NULL) ? CFSTR("com.chrispurusha.genbridge.test") : CFSTR("com.chrispurusha.genbridge");
}

void gb_outputs_load(tGbOutputs * list) {
    static _Thread_local char text[GB_OUTPUTS_TEXT];
    CFPropertyListRef         value = CFPreferencesCopyAppValue(PREFS_OUTPUTS, PREFS_APP);

    memset(list, 0, sizeof(*list));

    if (value == NULL) {
        return;
    }

    if ((CFGetTypeID(value) == CFStringGetTypeID()) && CFStringGetCString((CFStringRef)value, text, sizeof(text), kCFStringEncodingUTF8)) {
        read_all(list, text);
    }
    CFRelease(value);
}

void gb_outputs_save(const tGbOutputs * list) {
    static _Thread_local char text[GB_OUTPUTS_TEXT];

    (void)gb_outputs_write(list, "", text, sizeof(text));

    CFStringRef               value = CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);

    if (value != NULL) {
        CFPreferencesSetAppValue(PREFS_OUTPUTS, value, PREFS_APP);
        CFRelease(value);
    }
}
#endif

void gb_outputs_start(tGbOutputs * list, const char * uid, const char * name) {
    tGbOutputs known;

    gb_outputs_load(&known);
    memset(list, 0, sizeof(*list));
    (void)gb_outputs_add(list, uid, name);

    for (int i = 0; i < known.count; i++) {
        (void)gb_outputs_add(list, known.entry[i].uid, known.entry[i].name);
    }
}
