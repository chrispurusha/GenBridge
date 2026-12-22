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
// The Linux plugin/gbMidi.c, on SynthLib's timed ALSA sequencer layer. Same API; the reasons are gbMidi.c.md's, and
// "// notes §k" refers there.

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "gbMidi.h"
#include "synthlibMidiAlsa.h"
#include "synthlibMidiTimedAlsa.h"

static _Atomic bool     gReady      = false;
static _Atomic uint32_t gDest[GB_MIDI_MAX_DEST];    // where each destination is now: read by a send on the audio thread
static char             gName[GB_MIDI_MAX_DEST][GB_MIDI_NAME_LEN];

// notes §1
static _Atomic int      gCount      = 0;
static double           gCachedAt   = -1000.0;
static _Atomic bool     gCacheValid = false;
static pthread_mutex_t  gRefreshLock = PTHREAD_MUTEX_INITIALIZER;

#define GB_MIDI_WATCHERS    (32)

static pthread_mutex_t gWatchLock   = PTHREAD_MUTEX_INITIALIZER;
static tGbMidiChanged  gWatchFn[GB_MIDI_WATCHERS];
static void *          gWatchUser[GB_MIDI_WATCHERS];

void gb_midi_watch(tGbMidiChanged changed, void * user) {
    pthread_mutex_lock(&gWatchLock);

    for (int i = 0; i < GB_MIDI_WATCHERS; i++) {
        if ((gWatchFn[i] == NULL) || (gWatchUser[i] == user)) {
            gWatchFn[i]   = changed;
            gWatchUser[i] = user;
            break;
        }
    }

    pthread_mutex_unlock(&gWatchLock);
}

void gb_midi_unwatch(void * user) {
    pthread_mutex_lock(&gWatchLock);

    for (int i = 0; i < GB_MIDI_WATCHERS; i++) {
        if (gWatchUser[i] == user) {
            gWatchFn[i]   = NULL;
            gWatchUser[i] = NULL;
        }
    }

    pthread_mutex_unlock(&gWatchLock);
}

static double monotonic_seconds(void) {
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);

    return (double)ts.tv_sec + ((double)ts.tv_nsec * 1e-9);
}

void gb_midi_invalidate(void) {
    atomic_store(&gCacheValid, false);
}

// From the timed layer's own thread, as CoreMIDI's notification is from its own
static void setup_changed(void) {
    atomic_store(&gCacheValid, false);
    pthread_mutex_lock(&gWatchLock);

    for (int i = 0; i < GB_MIDI_WATCHERS; i++) {
        if (gWatchFn[i] != NULL) {
            gWatchFn[i](gWatchUser[i]);
        }
    }

    pthread_mutex_unlock(&gWatchLock);
}

bool gb_midi_init(void) {
    if ((atomic_load(&gReady) == false) && synthlib_midi_timed_open("GenBridge", setup_changed)) {
        atomic_store(&gReady, true);
    }
    return atomic_load(&gReady);
}

static bool cache_fresh(void) {
    return atomic_load(&gCacheValid) && ((monotonic_seconds() - gCachedAt) < 30.0);
}

static void refresh(void) {
    if (cache_fresh()) {
        return;
    }
    pthread_mutex_lock(&gRefreshLock);

    if (cache_fresh()) {    // two panels can both have passed the test above
        pthread_mutex_unlock(&gRefreshLock);
        return;
    }
    atomic_store(&gCacheValid, true);    // before the enumeration: a change during it must not be lost

    uint32_t total = synthlib_midi_alsa_count(false);
    int      found = 0;

    for (uint32_t i = 0; (i < total) && (found < GB_MIDI_MAX_DEST); i++) {
        MIDIEndpointRef endpoint                          = synthlib_midi_alsa_endpoint(false, i);
        char            name[SYNTHLIB_MIDI_PORT_NAME_MAX] = {0};

        if (endpoint == 0) {
            continue;
        }
        synthlib_midi_port_name(endpoint, name, sizeof(name));

        if (name[0] == '\0') {
            snprintf(name, sizeof(name), "destination %d", found + 1);
        }
        atomic_store(&gDest[found], synthlib_midi_timed_address(endpoint));
        snprintf(gName[found], GB_MIDI_NAME_LEN, "%s", name);
        found++;
    }

    atomic_store_explicit(&gCount, found, memory_order_release);    // entries first, count last
    gCachedAt = monotonic_seconds();
    pthread_mutex_unlock(&gRefreshLock);
}

int gb_midi_destination_count(void) {
    refresh();

    return atomic_load_explicit(&gCount, memory_order_acquire);
}

void gb_midi_destination_name(int index, char * out, unsigned long len) {
    refresh();

    if ((index < 0) || (index >= atomic_load_explicit(&gCount, memory_order_acquire))) {
        snprintf(out, len, "%s", "-");
        return;
    }

    snprintf(out, len, "%s", gName[index]);
}

int gb_midi_slot_for_name(const char * name) {
    refresh();

    if ((name == NULL) || (name[0] == '\0')) {
        return -1;
    }

    int count = atomic_load_explicit(&gCount, memory_order_acquire);

    for (int i = 0; i < count; i++) {
        if (strcmp(gName[i], name) == 0) {
            return i;
        }
    }

    return -1;
}

bool gb_midi_send(int index, const uint8_t * data, uint32_t length) {
    return gb_midi_send_at(index, data, length, 0);
}

// notes §3
bool gb_midi_send_at(int index, const uint8_t * data, uint32_t length, uint64_t hostTime) {
    if ((atomic_load(&gReady) == false) || (index < 0) || (index >= atomic_load_explicit(&gCount, memory_order_acquire))) {
        return false;
    }
    return synthlib_midi_timed_send(atomic_load(&gDest[index]), data, length, hostTime);
}
