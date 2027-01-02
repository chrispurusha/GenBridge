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
// Notes: Docs/code-notes/gbBridge.c.md - "// notes §k" refers there.


// notes §1

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/time.h>

#include <CoreAudio/HostTime.h>

#include "gbBridgePrivate.h"
#include "gbDraw.h"
#include "synthlibLog.h"
#include "gbStatus.h"

// FILE-LOCAL, AND FORWARD-DECLARED. A class let its members call each other in
// any order; a C file does not, and these are the ones nothing outside this file
// needs to see.
static uint8_t gb_channel_for(tGbBridge * self, int16_t incoming);
static void gb_close_capture(tGbBridge * self);
#define METER_SECONDS    (0.3)

static void gb_close_capture_locked(tGbBridge * self);
static void gb_device_list_changed(void * user);
static void gb_publish_midi_waiting(tGbBridge * self, bool waiting, const char * name);
static void gb_resolve_pending_midi(tGbBridge * self);
static bool gb_open_capture_locked(tGbBridge * self, const tDeviceInfo * info);
static void gb_publish_latency_breakdown(tGbBridge * self);
static void gb_publish_status(tGbBridge * self, const float *const * out, int32_t frames, double fill, float gain);
static void gb_look_again(tGbBridge * self);
static void gb_publish_waiting(tGbBridge * self, bool waiting, const char * name);
static bool gb_resolve_slot(const tDeviceInfo * list, uint32_t count, int slot, bool plays, tDeviceInfo * out);
static void gb_retune(tGbBridge * self);
static void gb_send_controller(tGbBridge * self, uint32_t id, double value, uint64_t hostTime);
static void gb_send_slot(tGbBridge * self);
static uint32_t gb_snapshot_latency(tGbBridge * self);
static void gb_start_worker(tGbBridge * self);
static void gb_stop_worker(tGbBridge * self);
static void gb_worker_loop(tGbBridge * self);

// The worker's own entry point. Declared here because start_worker() hands its address to
// pthread_create() before the function itself appears; a class had no such ordering to mind.
static void * gb_worker_entry(void * arg);

// From a CoreAudio thread: drop the cached list and wake the worker, nothing more.
static void gb_device_list_changed(void * user) {
    tGbBridge * self = (tGbBridge *)user;

    gb_device_list_invalidate();
    atomic_store(&self->deviceListChanged, true);
    gb_look_again(self);
    gb_send_message(self, "gbTitles", 1);      // notes §78 - the host's own panel lists the names too
}

// The audio thread's among others
static void gb_audio_wake(void * user) {
    gb_wake_worker((tGbBridge *)user);
}

// notes §75 - another GenBridge set the device this one is on, so this one reopens and its panel shows it
static void gb_audio_moved(void * user, uint32_t frames, double rate) {
    tGbBridge * self = (tGbBridge *)user;

    if (frames > 0) {
        atomic_store(&self->wantedFrames, (int)frames);
        atomic_store(&self->shownFrames, (int)frames);
        gb_send_message(self, "gbFrames", (int)frames);
    }

    if (rate > 0.0) {
        atomic_store(&self->wantedRate, rate);
        atomic_store(&self->shownRate, rate);
        gb_send_message(self, "gbRate", (int)rate);
    }
    gb_request_device(self);
}

// CoreMIDI's thread: the destination names moved, and an awaited destination may have arrived.
static void gb_midi_list_changed(void * user) {
    tGbBridge * self = (tGbBridge *)user;

    gb_send_message(self, "gbTitles", 1);      // notes §78
    gb_wake_worker(self);                      // notes §76
}

// notes §2
void gb_lock_config_from_host(tGbBridge * self, const char * who) {
    double began  = capture_bridge_now_ms();

    pthread_mutex_lock(&self->audio.configLock);

    double waited = capture_bridge_now_ms() - began;

    if (waited >= 20.0) {
        synthlib_log_line("HOST THREAD BLOCKED: %s waited %.0f ms for configLock - a device open was in "
                          "flight. This is what a spinning cursor looks like from in here", who, waited);
    }
}

static uint32_t gb_snapshot_latency(tGbBridge * self) {
    if (gb_playing(self)) {
        return 0;       // notes §79 - nothing it hands the host is late
    }
    double total = capture_bridge_snapshot_latency(&self->audio);

    if (self->instrument) {
        total += (atomic_load(&self->offsetMs) / 1000.0) * atomic_load(&self->audio.snapHostRate);
    }
    total += (atomic_load(&self->extraLatencyMs) / 1000.0) * atomic_load(&self->audio.snapHostRate);

    return (total > 0.0) ? (uint32_t)total : 0;
}

uint32_t gb_internal_latency(tGbBridge * self) {
    double total = capture_bridge_latency(&self->audio);

    return (total > 0.0) ? (uint32_t)total : 0;
}

uint32_t gb_report_latency(tGbBridge * self) {
    if (gb_playing(self)) {
        return 0;       // notes §79
    }
    double total = capture_bridge_latency(&self->audio);

    // notes §7
    if (self->instrument) {
        total += (atomic_load(&self->offsetMs) / 1000.0) * self->audio.hostRate;
    }
    total += (atomic_load(&self->extraLatencyMs) / 1000.0) * self->audio.hostRate;

    return (total > 0.0) ? (uint32_t)total : 0;
}

// notes §8
static uint8_t gb_channel_for(tGbBridge * self, int16_t incoming) {
    int forced = atomic_load(&self->midiChannel);

    return (forced <= 0) ? (uint8_t)(incoming & 0x0F) : (uint8_t)((forced - 1) & 0x0F);
}

// gbMeasure notes §20 - the test note goes where a played note would
uint8_t gb_measure_channel(tGbBridge * self) {
    return gb_channel_for(self, (int16_t)atomic_load(&self->lastNoteChannel));
}

// notes §15
static void gb_send_controller(tGbBridge * self, uint32_t id, double value, uint64_t hostTime) {
    uint32_t  index       = (uint32_t)(id - (uint32_t)GB_CC_BASE);
    uint8_t   channel     = gb_channel_for(self, (int16_t)((index / GB_CC_PER_CHANNEL) & 0x0F));
    uint32_t  controller  = index % GB_CC_PER_CHANNEL;
    int       destination = atomic_load(&self->midiDestination);
    uint8_t   message[3];

    if (value < 0.0) {
        value = 0.0;
    } else if (value > 1.0) {
        value = 1.0;
    }

    // notes §77 - only a value that moves goes on the wire; a new destination has heard nothing yet
    if (destination != self->lastWireDestination) {
        memset(self->lastWire, 0xFF, sizeof(self->lastWire));
        self->lastWireDestination = destination;
    }
    int16_t   wire        = (int16_t)((controller == (uint32_t)GB_CC_PITCHBEND) ? ((value * 16383.0) + 0.5)
                                                                         : ((value * 127.0) + 0.5));
    int16_t * last        = &self->lastWire[channel][controller];

    if (*last == wire) {
        return;
    }
    *last = wire;

    if (controller == (uint32_t)GB_CC_AFTERTOUCH) {
        // Channel pressure is two bytes, not three.
        message[0] = (uint8_t)(0xD0 | channel);
        message[1] = (uint8_t)wire;

        gb_midi_send_at(destination, message, 2, hostTime);
        return;
    }

    if (controller == (uint32_t)GB_CC_PITCHBEND) {
        // FOURTEEN BITS, centred at 8192 - the one controller that is not a 0..127 byte, and
        // the one a keyboard player notices immediately if it is wrong.
        int bend = wire;

        message[0] = (uint8_t)(0xE0 | channel);
        message[1] = (uint8_t)(bend & 0x7F);
        message[2] = (uint8_t)((bend >> 7) & 0x7F);

        gb_midi_send_at(destination, message, 3, hostTime);
        return;
    }

    if (controller > 127) {
        return;
    }
    message[0] = (uint8_t)(0xB0 | channel);
    message[1] = (uint8_t)controller;
    message[2] = (uint8_t)wire;

    gb_midi_send_at(destination, message, 3, hostTime);
}

// Peak-hold with a slow decay, which is what makes a meter readable: a true instantaneous peak
// on a 30 Hz repaint shows almost nothing of a transient.
// gbDraw notes §34. The panel may set the top to 0 in between: at worst one block's is kept or lost
static void meter_level(_Atomic float * top, _Atomic float * mean, float peak, float square, int32_t frames, double rate) {
    float was  = atomic_load(mean);
    float near = (rate > 0.0) ? (float)((double)frames / ((METER_SECONDS * rate) + (double)frames)) : 1.0f;

    atomic_store(mean, was + ((square - was) * near));

    if (peak > atomic_load(top)) {
        atomic_store(top, peak);
    }
}

static void gb_publish_status(tGbBridge * self, const float *const * out, int32_t frames, double fill, float gain) {
    tGbStatus * status            = gb_status(self->statusSlot);

    if (status == NULL) {
        return;
    }
    float       peak[GB_CHANNELS] = {0.0f, 0.0f};
    float       mean[GB_CHANNELS] = {0.0f, 0.0f};

    for (int c = 0; c < GB_CHANNELS; c++) {
        for (int32_t i = 0; i < frames; i++) {
            float magnitude = (out[c][i] < 0.0f) ? -out[c][i] : out[c][i];

            if (magnitude > peak[c]) {
                peak[c] = magnitude;
            }
            mean[c] += magnitude * magnitude;
        }

        peak[c] *= gain;
        mean[c] *= (frames > 0) ? ((gain * gain) / (float)frames) : 0.0f;
    }

    float       heldLeft          = atomic_load(&status->peakLeft) * 0.85f;
    float       heldRight         = atomic_load(&status->peakRight) * 0.85f;

    atomic_store(&status->peakLeft, (peak[0] > heldLeft) ? peak[0] : heldLeft);
    atomic_store(&status->peakRight, (peak[1] > heldRight) ? peak[1] : heldRight);

    meter_level(&status->topLeft, &status->meanLeft, peak[0], mean[0], frames, self->audio.hostRate);
    meter_level(&status->topRight, &status->meanRight, peak[1], mean[1], frames, self->audio.hostRate);

    atomic_store(&status->fillFrames, fill);
    atomic_store(&status->driftPpm, drift_measured_ppm(&self->audio.drift));
    atomic_store(&status->underruns, (int)atomic_load(&self->audio.ring.underflows));
    atomic_store(&status->resyncs, (int)atomic_load(&self->audio.resyncs));
}

// notes §20
void gb_send_latency_changed(tGbBridge * self) {
    gb_send_message(self, "gbLatency", 0);
}

static void gb_send_slot(tGbBridge * self) {
    gb_send_message(self, "gbStatusSlot", self->statusSlot);
}

void gb_send_message(tGbBridge * self, const char * id, int value) {
    // OUT THROUGH THE WRAPPER, because making an IMessage needs the host application object and
    // delivering one needs the IConnectionPoint - two things a plug-in can only touch in C++. What
    // the bridge knows is that it has something to say and what to call it; see tGbHostOps.
    if (self->hostOps.send_message != NULL) {
        self->hostOps.send_message(self->hostOps.user, id, value);
    }
}

// notes §22

static void gb_start_worker(tGbBridge * self) {
    if (self->workerActive) {
        return;
    }
    atomic_store(&self->workerQuit, false);
    self->workerActive = (pthread_create(&self->worker, NULL, gb_worker_entry, self) == 0);
}

static void gb_stop_worker(tGbBridge * self) {
    if (!self->workerActive) {
        return;
    }
    atomic_store(&self->workerQuit, true);
    gb_wake_worker(self);
    pthread_join(self->worker, NULL);
    self->workerActive = false;
}

void gb_wake_worker(tGbBridge * self) {
    pthread_mutex_lock(&self->wakeMutex);
    self->wakeFlag = true;
    pthread_cond_signal(&self->wakeCond);
    pthread_mutex_unlock(&self->wakeMutex);
}

void gb_request_device(tGbBridge * self) {
    atomic_store(&self->deviceAsked, true);
    gb_look_again(self);
}

// Nothing asked for: what is open may well stay as it is (notes §81)
static void gb_look_again(tGbBridge * self) {
    atomic_store(&self->lastDeviceRequestMs, capture_bridge_now_ms());
    atomic_store(&self->deviceDirty, true);
    gb_wake_worker(self);
}

// The panel reads this out of the shared block rather than being messaged, like every other live
// figure - see gbStatus.h.
static void gb_publish_waiting(tGbBridge * self, bool waiting, const char * name) {
    tGbStatus * status = gb_status(self->statusSlot);

    if (status == NULL) {
        return;
    }

    // NAME FIRST, FLAG SECOND. The panel only reads the name while the flag is up, so writing
    // them in this order means it can never show "waiting for" against a stale name.
    if (waiting && (name != NULL)) {
        snprintf(status->waitingName, sizeof(status->waitingName), "%s", name);
    }
    atomic_store(&status->waitingForDevice, waiting ? 1 : 0);
}

static void gb_publish_midi_waiting(tGbBridge * self, bool waiting, const char * name) {
    tGbStatus * status = gb_status(self->statusSlot);

    if (status == NULL) {
        return;
    }

    if (waiting && (name != NULL)) {
        snprintf(status->waitingMidiName, sizeof(status->waitingMidiName), "%s", name);
    }
    atomic_store(&status->waitingForMidi, waiting ? 1 : 0);
}

static void * gb_worker_entry(void * arg) {
    gb_worker_loop((tGbBridge *)arg);
    return NULL;
}

static void gb_worker_loop(tGbBridge * self) {
    while (!atomic_load(&self->workerQuit)) {
        pthread_mutex_lock(&self->wakeMutex);

        while (!self->wakeFlag && !atomic_load(&self->workerQuit)) {
            // notes §71 - asleep until woken, or until a pending buffer retry falls due
            double          retryAt = atomic_load(&self->audio.framesRetryAtMs);

            // notes §76 - and once a second while a MIDI destination is awaited
            if (atomic_load(&self->midiNamePending)) {
                double midiAt = capture_bridge_now_ms() + GB_MIDI_WAIT_POLL_MS;

                retryAt = ((retryAt <= 0.0) || (midiAt < retryAt)) ? midiAt : retryAt;
            }

            if (retryAt <= 0.0) {
                pthread_cond_wait(&self->wakeCond, &self->wakeMutex);
                continue;
            }
            double          wait    = retryAt - capture_bridge_now_ms();

            if (wait <= 0.0) {
                break;
            }
            struct timeval  now;
            struct timespec until;

            gettimeofday(&now, NULL);
            double          whole   = (double)now.tv_sec + ((double)now.tv_usec / 1.0e6) + (wait / 1000.0);

            until.tv_sec  = (time_t)whole;
            until.tv_nsec = (long)((whole - (double)until.tv_sec) * 1.0e9);

            if (pthread_cond_timedwait(&self->wakeCond, &self->wakeMutex, &until) == ETIMEDOUT) {
                break;
            }
        }
        self->wakeFlag = false;
        pthread_mutex_unlock(&self->wakeMutex);

        if (atomic_load(&self->workerQuit)) {
            break;
        }

        // notes §23
        while (atomic_load(&self->deviceDirty) && !atomic_load(&self->workerQuit)) {
            double waited = capture_bridge_now_ms() - atomic_load(&self->lastDeviceRequestMs);

            if (waited >= GB_DEVICE_SETTLE_MS) {
                break;
            }
            usleep((useconds_t)((GB_DEVICE_SETTLE_MS - waited) * 1000.0));
        }

        if (!atomic_load(&self->workerQuit) && atomic_exchange(&self->deviceDirty, false)) {
            gb_reconfigure(self);
        }

        // notes §71
        if (!atomic_load(&self->workerQuit) && capture_bridge_frames_arrived(&self->audio)) {
            gb_reconfigure(self);
        }

        // notes §80
        if (!atomic_load(&self->workerQuit) && capture_bridge_rate_moved(&self->audio)) {
            gb_reconfigure(self);
        }
        gb_resolve_pending_midi(self);

        if (atomic_load(&self->audio.retuneState) == eRetuneRequested) {
            gb_retune(self);
        }
        capture_bridge_log_resyncs(&self->audio);

        if (atomic_exchange(&self->measurePanic, false)) {
            synthlib_log_line("measure requested");
            gb_send_all_notes_off(self);
        }

        if (atomic_exchange(&self->measureStore, false)) {
            gb_store_measurement(self);
        }

        // notes §24
        while (atomic_load(&self->offsetDirty) && !atomic_load(&self->workerQuit)) {
            double waited = capture_bridge_now_ms() - atomic_load(&self->lastOffsetChangeMs);

            if (waited >= GB_OFFSET_SETTLE_MS) {
                break;
            }
            usleep((useconds_t)((GB_OFFSET_SETTLE_MS - waited) * 1000.0));
        }

        if (!atomic_load(&self->workerQuit) && atomic_exchange(&self->offsetDirty, false)) {
            uint32_t nowLatency = gb_snapshot_latency(self);

            if (nowLatency != self->reportedLatency) {
                self->reportedLatency = nowLatency;
                atomic_store(&self->latencyDirty, true);
            }
        }

        // notes §25
        if (atomic_load(&self->latencyDirty)) {
            // notes §26
            double ratio    = (atomic_load(&self->audio.snapRatio) > 0.0) ? atomic_load(&self->audio.snapRatio) : 1.0;
            double perMs    = (atomic_load(&self->audio.snapHostRate) > 0.0) ? (atomic_load(&self->audio.snapHostRate) / 1000.0) : 48.0;
            double ringPart = atomic_load(&self->audio.snapSetpoint) / ratio;
            double devPart  = (double)atomic_load(&self->audio.snapDeviceLatency) / ratio;
            double filtPart = capture_bridge_filter_frames(&self->audio) / ratio;
            double offPart  = (atomic_load(&self->offsetMs) / 1000.0) * atomic_load(&self->audio.snapHostRate);

            synthlib_log_line("latency %u smp (%.1f ms) = pipeline %.0f (setpoint would say %.0f: ring "
                              "%.0f + device %.0f + filter %.0f) + measured %.0f (%.1f ms)",
                              atomic_load(&self->reportedLatency), (double)atomic_load(&self->reportedLatency) / perMs,
                              atomic_load(&self->pipelineAvg), ringPart + devPart + filtPart,
                              ringPart, devPart, filtPart, offPart, offPart / perMs);
        }

        if (atomic_exchange(&self->latencyDirty, false)) {
            // notes §27
            gb_sync_offset_to_pair(self);
            gb_send_latency_changed(self);
            gb_publish_measurement(self);
        }
    }
}

static void gb_reconfigure_serialised(tGbBridge * self);

// notes §73 - one at a time: the worker's, and the host's at activation (gb_bridge_set_active())
void gb_reconfigure(tGbBridge * self) {
    pthread_mutex_lock(&self->reconfigLock);
    gb_reconfigure_serialised(self);
    pthread_mutex_unlock(&self->reconfigLock);
}

// notes §79 - each direction has its own device, and the two lists are numbered apart
static void gb_turn_direction(tGbBridge * self) {
    bool plays      = gb_playing(self);

    if ((atomic_load(&self->role) == GB_ROLE_ALIGN) || (plays == self->selectorPlays)) {
        return;
    }
    char uid[DEVICE_UID_LEN];

    pthread_mutex_lock(&self->audio.configLock);
    gb_capture_live_settings(self);
    memcpy(uid, self->deviceSelector, sizeof(uid));
    memcpy(self->deviceSelector, self->otherSelector, sizeof(uid));
    memcpy(self->otherSelector, uid, sizeof(uid));
    self->selectorPlays      = plays;
    self->savedDeviceName[0] = '\0';

    bool remembered = (self->deviceSelector[0] != '\0');

    pthread_mutex_unlock(&self->audio.configLock);

    pthread_mutex_lock(&self->outputsLock);
    bool listed     = plays && (self->outputs.count > 0);

    pthread_mutex_unlock(&self->outputsLock);

    atomic_store(&self->savedDevicePending, remembered);
    atomic_store(&self->deviceParamSeen, true);          // a slot that arrives now is a choice, not a restore
    atomic_store(&self->outputsFollow, true);
    atomic_store(&self->wantedDevice, (remembered || listed) ? -1 : 0);
    atomic_store(&self->wantedRate, 0.0);
    atomic_store(&self->wantedFrames, 0);
    atomic_store(&self->wantedChannels, 0);
    atomic_store(&self->wantedFirstChannel, -1);
    self->tellPanel          = true;
    synthlib_log_line("role: %s - %s", plays ? "PLAY OUT" : "CAPTURE", remembered ? "back to its own device" : "no device chosen for it yet");

    if (!remembered && !listed) {
        gb_publish_waiting(self, false, NULL);
        gb_send_message(self, "gbDeviceSlot", 0);
    }
    gb_send_message(self, "gbTitles", 1);
}

// What the device being opened is set to, for a panel still showing another's
static void gb_tell_settings(tGbBridge * self, const tDeviceSettings * settings) {
    self->tellPanel = false;
    gb_send_message(self, "gbFirstChannel", (int)settings->firstChannel);
    gb_send_message(self, "gbMode", (settings->captureChannels > 1) ? 1 : 0);
    gb_send_message(self, "gbTrim", (int)lround(trim_normalized((double)settings->trim) * 100000.0));

    if (settings->frames > 0) {
        gb_send_message(self, "gbFrames", (int)settings->frames);
    }

    if (settings->rate > 0.0) {
        gb_send_message(self, "gbRate", (int)settings->rate);
    }
}

// notes §81 - true: the one in use, or waited for, is the one that was forgotten, so it is let go
static bool gb_let_go_of_forgotten(tGbBridge * self) {
    if (!atomic_exchange(&self->outputForgotten, false) || !self->selectorPlays) {
        return false;
    }
    pthread_mutex_lock(&self->audio.configLock);
    pthread_mutex_lock(&self->outputsLock);
    bool gone  = (self->deviceSelector[0] != '\0') && (gb_outputs_find(&self->outputs, self->deviceSelector) < 0);
    bool empty = self->outputs.count == 0;

    pthread_mutex_unlock(&self->outputsLock);

    if (gone) {
        gb_capture_live_settings(self);        // for when it is chosen again
        self->deviceSelector[0]  = '\0';
        self->savedDeviceName[0] = '\0';
        atomic_store(&self->savedDevicePending, false);
    }
    pthread_mutex_unlock(&self->audio.configLock);

    if (gone && empty && !atomic_load(&self->outputChosen)) {
        atomic_store(&self->outputsFollow, false);      // as if None was chosen, and saved as that
        atomic_store(&self->wantedDevice, 0);
        gb_publish_waiting(self, false, NULL);
        gb_send_message(self, "gbDeviceSlot", 0);
    }
    return gone;
}

// notes §81 - which device to play out of. True: the one that is open stays as it is, and there is nothing to do
static bool gb_follow_outputs(tGbBridge * self, const tDeviceInfo * list, uint32_t count, int * index, bool forgot) {
    bool                asked  = atomic_exchange(&self->deviceAsked, false);
    bool                chosen = atomic_exchange(&self->outputChosen, false);
    bool                moved  = atomic_exchange(&self->outputsMoved, false) || forgot;
    const tDeviceInfo * best   = NULL;
    const tDeviceInfo * open   = NULL;

    atomic_store(&self->outputReturned, false);

    if (!self->selectorPlays) {
        return false;
    }

    if (chosen) {
        atomic_store(&self->outputsFollow, *index > 0);
        return false;
    }

    if (!atomic_load(&self->outputsFollow)) {
        return false;
    }

    for (uint32_t i = 0; atomic_load(&self->audio.running) && (i < count); i++) {
        if ((list[i].id == self->openId) && (list[i].outputChannels > 0)) {
            open = &list[i];
        }
    }

    pthread_mutex_lock(&self->outputsLock);
    gb_outputs_refresh(&self->outputs, list, count);
    (void)gb_outputs_best(&self->outputs, list, count, &best);
    pthread_mutex_unlock(&self->outputsLock);

    if (best == NULL) {
        if ((self->deviceSelector[0] == '\0') && (*index != 0)) {
            atomic_store(&self->wantedDevice, 0);
            *index = 0;
            gb_send_message(self, "gbDeviceSlot", 0);
        }
        return false;       // what the project names is waited for, as in Capture
    }

    if ((open != NULL) && (open != best) && !moved && atomic_load(&self->hostPlaying)) {
        synthlib_log_line("'%s' is back and preferred to '%s' - taken when the host stops", best->name, open->name);
        atomic_store(&self->outputReturned, true);
        best = open;
    }
    int slot = gb_slot_for_uid(true, best->uid);

    if (slot < 0) {
        return false;
    }
    atomic_store(&self->deviceListChanged, false);
    atomic_store(&self->savedDevicePending, false);
    gb_publish_waiting(self, false, NULL);

    if (slot != *index) {
        atomic_store(&self->wantedDevice, slot);
        *index = slot;
        gb_send_message(self, "gbDeviceSlot", slot);
    }

    if ((best == open) && !asked) {
        self->appliedDevice = slot;
        return true;
    }

    if (strcmp(best->uid, self->deviceSelector) != 0) {
        synthlib_log_line("playing out: taking '%s', the most preferred that is connected", best->name);
        self->tellPanel = true;
    }
    return false;
}

// One picked by hand goes above every other that is connected
static void gb_prefer_output(tGbBridge * self, const tDeviceInfo * device, const tDeviceInfo * list, uint32_t count) {
    pthread_mutex_lock(&self->outputsLock);
    gb_outputs_prefer(&self->outputs, device->uid, device->name, list, count);
    gb_outputs_save(&self->outputs);
    pthread_mutex_unlock(&self->outputsLock);
}

void gb_bridge_outputs(tGbBridge * self, tGbOutputsView * view) {
    pthread_mutex_lock(&self->outputsLock);
    view->list     = self->outputs;
    pthread_mutex_unlock(&self->outputsLock);
    view->returned = atomic_load(&self->outputReturned);
}

static void gb_change_outputs(tGbBridge * self, int i, int by) {
    pthread_mutex_lock(&self->outputsLock);
    bool changed = (by == 0) ? gb_outputs_forget(&self->outputs, i) : gb_outputs_move(&self->outputs, i, by);

    if (changed) {
        gb_outputs_save(&self->outputs);
    }
    pthread_mutex_unlock(&self->outputsLock);

    if (changed) {
        atomic_store((by != 0) ? &self->outputsMoved : &self->outputForgotten, true);
        gb_look_again(self);
    }
}

void gb_bridge_output_move(tGbBridge * self, int i, int by) {
    gb_change_outputs(self, i, by);
}

void gb_bridge_output_forget(tGbBridge * self, int i) {
    gb_change_outputs(self, i, 0);
}

void gb_bridge_transport(tGbBridge * self, bool playing) {
    bool was = atomic_exchange(&self->hostPlaying, playing);

    if (was && !playing && atomic_exchange(&self->outputReturned, false)) {
        gb_look_again(self);
    }
}

static void gb_reconfigure_serialised(tGbBridge * self) {
    gb_turn_direction(self);

    tDeviceInfo list[DEVICE_MAX];
    uint32_t    count = device_enumerate(list, DEVICE_MAX);
    tDeviceInfo chosen;
    bool        found = false;

    bool        forgot = gb_let_go_of_forgotten(self);
    int         index  = atomic_load(&self->wantedDevice);

    // HOST INPUT OPENS NOTHING, and closes whatever was open. Holding a capture device while the
    // audio is coming from the host would keep hardware nobody is listening to - and on a device
    // that is also the host's own interface, it would keep imposing a buffer size on it.
    if (atomic_load(&self->captureSource) == GB_SOURCE_HOST) {
        pthread_mutex_lock(&self->audio.configLock);
        gb_close_capture_locked(self);
        pthread_mutex_unlock(&self->audio.configLock);

        gb_publish_waiting(self, false, NULL);

        tGbStatus * status     = gb_status(atomic_load(&self->statusSlot));

        if (status != NULL) {
            snprintf(status->deviceName, sizeof(status->deviceName), "%s", "Host input");
            atomic_store(&status->active, true);
        }
        // WHAT THE HOST IS TOLD IS THE CORRECTION AND NOTHING ELSE. gb_report_latency() adds the
        // pipeline term to it, and with nothing open that term is already zero - nominalRatio is 0,
        // so gb_internal_latency_frames() returns 0 rather than dividing by it.
        uint32_t    nowLatency = gb_report_latency(self);

        if (nowLatency != atomic_load(&self->reportedLatency)) {
            atomic_store(&self->reportedLatency, nowLatency);
            gb_send_latency_changed(self);
        }
        synthlib_log_line("capture source: HOST INPUT - no device opened, latency %u samples", nowLatency);
        return;
    }

    // params notes §6 - an aligning instance captures nothing, so it holds no device either: one it
    // kept open would share the device with the instance it is aligning and pin its buffer size
    if (atomic_load(&self->role) == GB_ROLE_ALIGN) {
        pthread_mutex_lock(&self->audio.configLock);
        gb_close_capture_locked(self);
        pthread_mutex_unlock(&self->audio.configLock);
        gb_publish_waiting(self, false, NULL);
        synthlib_log_line("role: ALIGN - no device opened (slot %d kept for a return to Capture)", index);
        return;
    }
    bool picked = atomic_load(&self->outputChosen);

    if (gb_follow_outputs(self, list, count, &index, forgot)) {
        return;
    }
    synthlib_log_line("reconfigure: slot %d, saved uid '%s'", index, self->deviceSelector);

    // notes §74 - the list changed under us, which is not a choice: follow the device, not its slot
    if (  atomic_exchange(&self->deviceListChanged, false) && (self->deviceSelector[0] != '\0')
       && (index == self->appliedDevice) && !atomic_load(&self->savedDevicePending)) {
        int slot = gb_slot_for_uid(self->selectorPlays, self->deviceSelector);

        if (slot < 0) {
            atomic_store(&self->savedDevicePending, true);
            synthlib_log_line("device list changed: '%s' is gone - waiting for it rather than opening slot %d",
                              self->deviceSelector, index);
        } else if (slot != index) {
            synthlib_log_line("device list changed: '%s' moved from slot %d to %d - following it",
                              self->deviceSelector, index, slot);
            atomic_store(&self->wantedDevice, slot);
            index = slot;
            gb_send_message(self, "gbDeviceSlot", slot);
        }
    }

    // notes §28
    if (atomic_load(&self->savedDevicePending) && !(self->deviceSelector[0] == '\0')) {
        found = device_find(self->deviceSelector, !self->selectorPlays, &chosen);

        if (found) {
            atomic_store(&self->savedDevicePending, false);
            gb_publish_waiting(self, false, NULL);

            int slot = gb_slot_for_uid(self->selectorPlays, chosen.uid);

            if (slot >= 0) {
                atomic_store(&self->wantedDevice, slot);
                index = slot;
                gb_send_message(self, "gbDeviceSlot", slot);
            }
            synthlib_log_line("saved device '%s' present - opening it", chosen.name);
        } else {
            // Device not present, don't modify deviceSelector - preserve the saved intent.
            // gb_publish_waiting(self, true, (savedDeviceName[0] == '\0') ? deviceSelector
            //                                               : savedDeviceName);
            synthlib_log_line("saved device '%s' not present - waiting (not modifying deviceSelector)",
                              (self->savedDeviceName[0] == '\0') ? self->deviceSelector : self->savedDeviceName);
        }
    } else if (index >= 0) {
        gb_publish_waiting(self, false, NULL);
        found = gb_resolve_slot(list, count, index, self->selectorPlays, &chosen);
    }

    // Before any parameter has arrived, the saved UID is what a reopened project has to go on.
    // It is no longer a competing selector: the controller resolves the same UID to the same
    // slot and sets the parameter to match, so what arrives next agrees with what opened here.
    if (!found && (index < 0) && !(self->deviceSelector[0] == '\0')) {
        found = device_find(self->deviceSelector, !self->selectorPlays, &chosen);
        synthlib_log_line("no parameter yet - restoring saved uid: %s", found ? chosen.name : "not present");
    }

    // notes §29
    if (!found && (index < 0)) {
        synthlib_log_line("nothing selected yet - staying idle");
    }

    if (!found) {
        synthlib_log_line("slot %d resolved to nothing - staying closed", index);
    } else {
        synthlib_log_line("slot %d -> '%s'", index, chosen.name);
    }
    // What gb_close_capture_locked(self) must NOT hand back, because we are about to reopen it. Zero
    // when the reconfigure is a genuine device change or a close, where the restore is right.
    self->audio.keepSettingsFor = found ? chosen.id : 0;

    double heldFrom = capture_bridge_now_ms();

    self->audio.openUnlockedMs  = 0.0;
    pthread_mutex_lock(&self->audio.configLock);
    gb_close_capture_locked(self);
    self->audio.keepSettingsFor = 0;

    if (found) {
        // Recorded only on SUCCESS. Writing it before the attempt meant a device that failed to
        // open still became the thing the project saved and reopened with.
        if (gb_open_capture_locked(self, &chosen)) {
            snprintf(self->deviceSelector, sizeof(self->deviceSelector), "%s", chosen.uid);
            self->appliedDevice = index;
            self->openId        = chosen.id;

            if (picked && self->selectorPlays) {
                gb_prefer_output(self, &chosen, list, count);
            }
        } else {
            self->audio.running = false;
            synthlib_log_line("open failed - selection unchanged, staying closed");
        }
    }
    uint32_t nowLatency = self->audio.running ? gb_report_latency(self) : 0;
    double   held       = capture_bridge_now_ms() - heldFrom - self->audio.openUnlockedMs; // notes §73 - the time the host could wait

    pthread_mutex_unlock(&self->audio.configLock);

    // THE OTHER HALF OF THE SPINNING CURSOR. This is how long the worker owned the lock that
    // every host-thread entry point waits for; gb_lock_config_from_host(self) reports the wait from
    // the other side. The two together say whether a beachball was this plug-in's doing.
    if (held >= 20.0) {
        // BROKEN DOWN, because "it held the lock for 1441 ms" says a refactor is needed and not
        // WHICH of the three things inside it to move first.
        synthlib_log_line("reconfigure held configLock for %.0f ms (close+probe %.0f, rate+buffer %.0f, "
                          "open %.0f, of which %.0f with it released) - anything the host asked of this plug-in on its "
                          "own thread waited behind it", held,
                          (self->audio.gPhaseIdle > heldFrom) ? (self->audio.gPhaseIdle - heldFrom) : 0.0,
                          (self->audio.gPhaseOpen > self->audio.gPhaseProps) ? (self->audio.gPhaseOpen - self->audio.gPhaseProps) : 0.0,
                          (self->audio.gPhaseOpen > 0.0) ? (capture_bridge_now_ms() - self->audio.gPhaseOpen) : 0.0, self->audio.openUnlockedMs);
    }

    // Told OUTSIDE the lock: restartComponent re-enters the plug-in, and a host is entitled to
    // call straight back into it - including into process(), which trylocks this same mutex.
    if (nowLatency != self->reportedLatency) {
        self->reportedLatency = nowLatency;
        gb_send_latency_changed(self);
        synthlib_log_line("latency now %u samples - asked the host to re-read it", nowLatency);
    }
}

// notes §30
static bool gb_resolve_slot(const tDeviceInfo * list, uint32_t count, int slot, bool plays, tDeviceInfo * out) {
    uint32_t seen = 1;      // slot 0 is None, so the first real device is slot 1

    if (slot <= 0) {
        return false;       // None: nothing to open, and gb_reconfigure(self) closes what is open
    }

    for (uint32_t i = 0; i < count; i++) {
        if ((plays ? list[i].outputChannels : list[i].inputChannels) == 0) {
            continue;
        }

        if ((int)seen == slot) {
            *out = list[i];
            return true;
        }
        seen++;
    }

    return false;
}

// Take the setpoint the observed block size asks for, then tell the host its latency moved. Worker thread only.
static void gb_retune(tGbBridge * self) {
    if (!capture_bridge_retune(&self->audio)) {
        return;
    }
    gb_publish_latency_breakdown(self);

    tGbStatus * status     = gb_status(self->statusSlot);
    uint32_t    nowLatency = gb_snapshot_latency(self);

    if (status != NULL) {
        atomic_store(&status->setpointFrames, atomic_load(&self->audio.snapSetpoint));
    }

    if (nowLatency != self->reportedLatency) {
        synthlib_log_line("latency %u -> %u", atomic_load(&self->reportedLatency), nowLatency);
        self->reportedLatency = nowLatency;
        gb_send_latency_changed(self);
    }
}

// The pair a measurement belongs to. Both halves matter: the same synth reached over USB and
// over DIN answers at different speeds, and two synths on one interface are not comparable.
// notes §70 - and the device buffer: Overbridge adds latency of its own that grows faster than the buffer,
// so a measurement holds for the buffer it was taken at. An entry with frames 0 is from before that and
// fits any buffer, as it always did.
tMeasured * gb_measured_for(tGbBridge * self, const char * audioUid, const char * midiDest, uint32_t frames, bool create) {
    for (uint32_t i = 0; i < self->measuredCount; i++) {
        if (  (strncmp(self->measured[i].audioUid, audioUid, DEVICE_UID_LEN) == 0)
           && (strncmp(self->measured[i].midiDest, midiDest, GB_MIDI_NAME_LEN) == 0)
           && ((self->measured[i].frames == frames) || (self->measured[i].frames == 0u))) {
            return &self->measured[i];
        }
    }

    if (!create) {
        return NULL;
    }
    uint32_t slot = self->measuredCount;

    if (self->measuredCount < GB_MAX_MEASURED) {
        self->measuredCount++;
    } else {
        memmove(&self->measured[0], &self->measured[1], sizeof(tMeasured) * (GB_MAX_MEASURED - 1));
        slot = GB_MAX_MEASURED - 1;
    }
    memset(&self->measured[slot], 0, sizeof(self->measured[slot]));
    strncpy(self->measured[slot].audioUid, audioUid, DEVICE_UID_LEN - 1);
    strncpy(self->measured[slot].midiDest, midiDest, GB_MIDI_NAME_LEN - 1);
    self->measured[slot].frames = frames;

    return &self->measured[slot];
}

// notes §70 - the pair's measurement at the buffer nearest this one, to carry over as an estimate
const tMeasured * gb_measured_nearest(tGbBridge * self, const char * audioUid, const char * midiDest, uint32_t frames) {
    const tMeasured * best = NULL;

    for (uint32_t i = 0; i < self->measuredCount; i++) {
        const tMeasured * m = &self->measured[i];

        if ((strncmp(m->audioUid, audioUid, DEVICE_UID_LEN) != 0) || (strncmp(m->midiDest, midiDest, GB_MIDI_NAME_LEN) != 0)) {
            continue;
        }

        if (  (best == NULL)
           || (labs((long)m->frames - (long)frames) < labs((long)best->frames - (long)frames))) {
            best = m;
        }
    }

    return best;
}

void gb_current_midi_name(tGbBridge * self, char * out, unsigned long len) {
    // notes §76 - an awaited destination is still the one the project names, and saves as such
    if (atomic_load(&self->midiNamePending)) {
        pthread_mutex_lock(&self->midiNameLock);
        snprintf(out, len, "%s", self->wantedMidiName);
        pthread_mutex_unlock(&self->midiNameLock);
        return;
    }
    gb_midi_destination_name(atomic_load(&self->midiDestination), out, len);
}

// notes §76 - from the state parser: the destination a project names, found or awaited
void gb_restore_midi_destination(tGbBridge * self, const char * name) {
    if ((name[0] == '\0') || (strcmp(name, "-") == 0)) {
        return;     // saved with no destination: nothing to look for
    }
    int slot = gb_midi_slot_for_name(name);

    pthread_mutex_lock(&self->midiNameLock);
    snprintf(self->wantedMidiName, sizeof(self->wantedMidiName), "%s", name);
    pthread_mutex_unlock(&self->midiNameLock);

    atomic_store(&self->midiParamSeen, false);

    if (slot >= 0) {
        atomic_store(&self->midiNamePending, false);
        atomic_store(&self->midiDestination, slot);
        gb_publish_midi_waiting(self, false, NULL);
    } else {
        atomic_store(&self->midiDestination, -1);
        atomic_store(&self->midiNamePending, true);
        gb_publish_midi_waiting(self, true, name);
        synthlib_log_line("MIDI destination '%s' is absent - sending nothing until it appears", name);
        gb_wake_worker(self);
    }
}

// WORKER THREAD. notes §76 - adopts the awaited destination once it is in the list.
static void gb_resolve_pending_midi(tGbBridge * self) {
    if (!atomic_load(&self->midiNamePending)) {
        return;
    }
    char name[GB_MIDI_NAME_LEN];

    pthread_mutex_lock(&self->midiNameLock);
    snprintf(name, sizeof(name), "%s", self->wantedMidiName);
    pthread_mutex_unlock(&self->midiNameLock);

    gb_midi_invalidate();      // nothing may have told this process the list changed
    int  slot     = gb_midi_slot_for_name(name);
    bool expected = true;

    if ((slot >= 0) && atomic_compare_exchange_strong(&self->midiNamePending, &expected, false)) {
        atomic_store(&self->midiDestination, slot);
        gb_publish_midi_waiting(self, false, NULL);
        gb_send_message(self, "gbMidiSlot", slot);
        synthlib_log_line("MIDI destination '%s' appeared at slot %d", name, slot);
    }
}

void gb_remember_offset_pair(tGbBridge * self, const char * destination) {
    snprintf(self->offsetUid, sizeof(self->offsetUid), "%s", gb_audio_key(self));
    snprintf(self->offsetDest, sizeof(self->offsetDest), "%s", destination);
}

// WORKER THREAD ONLY. The +/- arrives on the audio thread, which stores the atomic and asks for
// a latency update; the table write happens here instead, because gb_measured_for(self) can allocate a
// slot and memmove the array and that has no business running under a process() call.
void gb_sync_offset_to_pair(tGbBridge * self) {
    // THE KEY IS THE AUDIO SOURCE, which in host-input mode is not a device UID - see gb_audio_key().
    // Testing deviceSelector here meant that in that mode there was no pair to fold the correction
    // into, so a measured or nudged offset was never written down.
    if (!self->instrument || (gb_audio_key(self)[0] == '\0')) {
        return;
    }
    char        destination[GB_MIDI_NAME_LEN];

    gb_current_midi_name(self, destination, sizeof(destination));

    tMeasured * entry = gb_measured_for(self, gb_audio_key(self), destination, self->audio.openDeviceFrames, true);

    if (entry != NULL) {
        // notes §70 - a correction set by hand at a buffer never measured keeps the estimate's share
        if ((entry->hardwareSamples == 0u) && (self->hardwareSamples > 0u)) {
            entry->hardwareSamples = self->hardwareSamples;
        }
        entry->offsetMs = atomic_load(&self->offsetMs);
    }
    gb_remember_offset_pair(self, destination);
}

// notes §31
void gb_publish_measurement(tGbBridge * self) {
    gb_publish_latency_breakdown(self);
}

// Every component of the reported figure, so the panel can show where the time actually goes
// rather than one number nobody can argue with.
static void gb_publish_latency_breakdown(tGbBridge * self) {
    tGbStatus * status   = gb_status(self->statusSlot);

    if (status == NULL) {
        return;
    }
    // FROM THE SNAPSHOT, not the fields. This is called both with configLock held (from the
    // open and from retune) and without it (from the worker's idle publish), so it cannot take
    // the lock and must not read anything the lock protects.
    double      setpoint = atomic_load(&self->audio.snapSetpoint);
    double      ratio    = atomic_load(&self->audio.snapRatio);

    if (ratio <= 0.0) {
        ratio = 1.0;
    }
    atomic_store(&status->ringSamples, (int)(setpoint / ratio));
    atomic_store(&status->deviceSamples, (int)((double)atomic_load(&self->audio.snapDeviceLatency) / ratio));
    atomic_store(&status->deviceBufferSamples, (int)((double)self->audio.openDeviceFrames / ratio));
    atomic_store(&status->filterSamples, (int)(capture_bridge_filter_frames(&self->audio) / ratio));
    atomic_store(&status->hostRate, (int)atomic_load(&self->audio.snapHostRate));
    atomic_store(&status->measuredSamples, (int)self->hardwareSamples);
    atomic_store(&status->measureCompensated, self->measureCompensated ? 1 : 0);
    atomic_store(&status->measuredAtFrames, (int)self->measuredAtFrames);
    atomic_store(&status->measureEstimated, self->measureEstimated ? 1 : 0);
    atomic_store(&status->measuredLow, atomic_load(&self->measureTripLow));
    atomic_store(&status->measuredHigh, atomic_load(&self->measureTripHigh));
    atomic_store(&status->measuredTrips, atomic_load(&self->measureTripsUsed));
    atomic_store(&status->offsetSamples, (int)((atomic_load(&self->offsetMs) / 1000.0) * atomic_load(&self->audio.snapHostRate)));
    atomic_store(&status->latencySamples, (int)gb_snapshot_latency(self));
    atomic_store(&status->recommendedFrames, self->audio.recommendedSetpoint);
    atomic_store(&status->eventsIn, (int)atomic_load(&self->eventsIn));
    atomic_store(&status->eventsOut, (int)atomic_load(&self->eventsOut));
}

static bool gb_open_capture_locked(tGbBridge * self, const tDeviceInfo * info) {
    char              key[DEVICE_UID_LEN];

    gb_settings_key(info->uid, self->selectorPlays, key, sizeof(key));

    tDeviceSettings * settings  = gb_ensure_settings(self, key);

    // A rate or buffer size chosen since the last open takes precedence over what was stored,
    // and is then stored itself - so the choice survives the next reopen of the project.
    if (atomic_load(&self->wantedRate) > 0.0) {
        settings->rate = atomic_exchange(&self->wantedRate, 0.0);
    }

    if (atomic_load(&self->wantedFrames) > 0) {
        settings->frames = (uint32_t)atomic_exchange(&self->wantedFrames, 0);
    }
    // notes §72 - a device picked by hand that has no size of its own yet takes the Buffer the panel shows
    bool              byHand    = atomic_exchange(&self->deviceChosenByHand, false);

    if (byHand && (settings->frames == 0)) {
        int shown = atomic_load(&self->shownFrames);

        settings->frames = (uint32_t)((shown > 0) ? shown : GB_FRAMES_SHOWN_DEFAULT);
        synthlib_log_line("device picked by hand: asking it for the panel's %u frames", settings->frames);
    }

    if (atomic_load(&self->wantedChannels) > 0) {
        settings->captureChannels = (uint32_t)atomic_exchange(&self->wantedChannels, 0);
    }

    if (atomic_load(&self->wantedFirstChannel) >= 0) {
        settings->firstChannel = (uint32_t)atomic_exchange(&self->wantedFirstChannel, -1);
    }
    // notes §32
    uint32_t          available = self->selectorPlays ? info->outputChannels : info->inputChannels;
    uint32_t          first     = settings->firstChannel;
    uint32_t          wantCount = settings->captureChannels;

    if (available == 0) {
        synthlib_log_line("device '%s' reports no %s channels", info->name, self->selectorPlays ? "output" : "input");
        return false;
    }

    if (first >= available) {
        synthlib_log_line("first channel %u past the device's %u - using channel 1", first + 1, available);
        first = 0;
    }

    if ((first + wantCount) > available) {
        wantCount = available - first;      // at least 1, since first < available
        synthlib_log_line("only %u channel(s) available from %u - using %u",
                          available - first, first + 1, wantCount);
    }

    // notes §33
    if (first != settings->firstChannel) {
        settings->firstChannel = first;
        gb_send_message(self, "gbFirstChannel", (int)first);
    }

    // Same again for the width. A one-channel device cannot give a stereo pair, and the capture
    // callback widens the single channel rather than failing - but the panel must not go on
    // saying "Stereo" over a mono capture.
    if (wantCount != settings->captureChannels) {
        settings->captureChannels = wantCount;
        gb_send_message(self, "gbMode", (int)((wantCount > 1) ? 1 : 0));
    }
    atomic_store(&self->appliedFirst, (int)first);

    // A host that sends these back unchanged, as it does on opening a project, reopens nothing
    if (settings->frames > 0) {
        atomic_store(&self->shownFrames, (int)settings->frames);
    }

    if (settings->rate > 0.0) {
        atomic_store(&self->shownRate, settings->rate);
    }

    if (byHand || self->tellPanel) {
        gb_tell_settings(self, settings);
    }
    tCaptureBridgeSettings device       = {
        .frames       = settings->frames, .rate     = settings->rate, .targetMs = settings->targetMs,
        .firstChannel = first,            .channels = wantCount,      .plays    = self->selectorPlays
    };
    float                  trim         = settings->trim; // *settings may move while the lock is let go

    if (!capture_bridge_open(&self->audio, info, &device)) {
        return false;
    }
    atomic_store(&self->trimGain, trim);

    uint32_t               deviceFrames = self->audio.openDeviceFrames;

    // Whatever was measured for this device and destination before.
    {
        char              destination[GB_MIDI_NAME_LEN];

        gb_current_midi_name(self, destination, sizeof(destination));

        // notes §70 - this buffer's own measurement, or the nearest one's carried over and said so
        const tMeasured * previous = gb_measured_for(self, info->uid, destination, deviceFrames, false);
        bool              estimate = false;

        if (previous == NULL) {
            previous = gb_measured_nearest(self, info->uid, destination, deviceFrames);
            estimate = (previous != NULL);
        }
        self->hardwareSamples    = (previous != NULL) ? previous->hardwareSamples : 0;
        self->measureCompensated = (previous != NULL) && previous->compensated;
        self->measuredAtFrames   = (previous != NULL) ? previous->frames : 0;
        self->measureEstimated   = estimate;

        // notes §42
        if (  (strncmp(self->offsetUid, info->uid, DEVICE_UID_LEN) != 0)
           || (strncmp(self->offsetDest, destination, GB_MIDI_NAME_LEN) != 0)
           || (self->offsetFrames != deviceFrames)) {
            atomic_store(&self->offsetMs, (previous != NULL) ? previous->offsetMs : 0.0);
            gb_remember_offset_pair(self, destination);
            self->offsetFrames = deviceFrames;
            gb_send_message(self, "gbOffset", (int)lround(atomic_load(&self->offsetMs) * 1000.0));
        }
    }

    tGbStatus * status = gb_status(self->statusSlot);

    snprintf(status->deviceName, sizeof(status->deviceName), "%s", info->name);
    atomic_store(&status->deviceRate, (int)self->audio.openDeviceRate);
    atomic_store(&status->deviceFrames, (int)deviceFrames);
    atomic_store(&status->setpointFrames, self->audio.setpointFrames);
    atomic_store(&status->deviceShared, atomic_load(&self->audio.deviceShared) ? 1 : 0);
    atomic_store(&status->active, true);

    gb_publish_latency_breakdown(self);

    return true;
}

static void gb_close_capture_locked(tGbBridge * self) {
    tGbStatus * status = gb_status(self->statusSlot);

    if (status != NULL) {
        // Cleared, not just marked inactive: a stale device name outlives the device and the
        // panel goes on naming something it is no longer connected to.
        atomic_store(&status->active, false);
        atomic_store(&status->deviceRate, 0);
        atomic_store(&status->latencySamples, 0);
        status->deviceName[0] = '\0';
    }
    capture_bridge_close(&self->audio);
}

static void gb_close_capture(tGbBridge * self) {
    pthread_mutex_lock(&self->reconfigLock);   // notes §73 - not in the middle of an open's slow half
    pthread_mutex_lock(&self->audio.configLock);
    gb_close_capture_locked(self);
    pthread_mutex_unlock(&self->audio.configLock);
    pthread_mutex_unlock(&self->reconfigLock);
}
// notes §49

tGbBridge * gb_bridge_create(bool instrument) {
    tGbBridge * self = (tGbBridge *)calloc(1, sizeof(tGbBridge));

    if (self == NULL) {
        return NULL;
    }
    // WHAT IS NOT ZERO. calloc has done the rest, which is what a C++ member initialiser list was
    // doing one field at a time - and the few below are the ones where zero would be a lie: no
    // status slot yet, a ratio that is a DIVISOR, and the "nothing chosen" that -1 means.
    self->instrument          = instrument;
    atomic_store(&self->statusSlot, gb_status_claim());
    capture_bridge_init(&self->audio, &(tCaptureBridgeHooks){self, gb_audio_wake, gb_audio_moved});
    atomic_store(&self->testNote, GB_MEASURE_NOTE);
    atomic_store(&self->trimGain, 1.0f);
    atomic_store(&self->wantedDevice, -1);
    atomic_store(&self->wantedFirstChannel, -1);
    atomic_store(&self->appliedFirst, -1);
    self->measureState        = eMeasureIdle;
    self->appliedDevice       = -1;

    if (instrument) {
        gb_midi_init();
    }
    pthread_mutex_init(&self->reconfigLock, NULL);
    pthread_mutex_init(&self->wakeMutex, NULL);
    pthread_mutex_init(&self->midiNameLock, NULL);
    pthread_mutex_init(&self->outputsLock, NULL);
    gb_outputs_load(&self->outputs);
    atomic_store(&self->outputsFollow, true);
    atomic_store(&self->passOn, true);
    pthread_cond_init(&self->wakeCond, NULL);
    memset(self->lastWire, 0xFF, sizeof(self->lastWire));    // -1 throughout: nothing sent yet
    self->lastWireDestination = -1;

    return self;
}

void gb_bridge_destroy(tGbBridge * self) {
    if (self == NULL) {
        return;
    }
    gb_stop_worker(self);
    gb_close_capture(self);
    gb_status_release(atomic_load(&self->statusSlot));
    free(self->stateBlob);       // the blob the host last asked for; see gb_bridge_state()

    pthread_cond_destroy(&self->wakeCond);
    pthread_mutex_destroy(&self->wakeMutex);
    pthread_mutex_destroy(&self->midiNameLock);
    pthread_mutex_destroy(&self->outputsLock);
    capture_bridge_free(&self->audio);
    pthread_mutex_destroy(&self->reconfigLock);

    free(self);
}

void gb_bridge_connect(tGbBridge * self, const tGbHostOps * ops) {
    self->hostOps = *ops;

    // The status slot, announced once. The panel reads the meters and the drift figures straight
    // out of that slot rather than being sent a message per frame.
    gb_send_slot(self);
    synthlib_log_line("connected to controller, published status slot %d", atomic_load(&self->statusSlot));
}

void gb_bridge_disconnect(tGbBridge * self) {
    tGbHostOps none = {NULL, NULL};

    self->hostOps = none;
}

void gb_bridge_watch_devices(tGbBridge * self) {
    // Hot-plug. Nothing noticed a device appearing before this, so a plug-in waiting for a saved
    // interface would have waited until the user touched a control - see device_watch_list().
    device_watch_list(gb_device_list_changed, self);

    if (self->instrument) {
        gb_midi_watch(gb_midi_list_changed, self);
    }
}

void gb_bridge_unwatch_devices(tGbBridge * self) {
    gb_midi_unwatch(self);
    device_unwatch_list(self);
    gb_close_capture(self);
}

// notes §50
void gb_bridge_set_active(tGbBridge * self, bool active) {
    if (active) {
        gb_start_worker(self);
        gb_reconfigure(self);       // synchronous: latency must be known before the host asks
    } else {
        gb_stop_worker(self);
        gb_close_capture(self);
    }
}

// notes §51
void gb_bridge_setup_processing(tGbBridge * self, double sampleRate, int32_t maxBlockFrames,
                                bool offline) {
    // notes §52
    gb_lock_config_from_host(self, "setupProcessing");

    capture_bridge_setup(&self->audio, sampleRate, (uint32_t)maxBlockFrames);

    pthread_mutex_unlock(&self->audio.configLock);

    if (offline != atomic_load(&self->offlineRender)) {
        synthlib_log_line("host set process mode %s%s", offline ? "OFFLINE" : "realtime",
                          offline ? " - a bounce in this mode captures nothing, the device runs in real"
                          " time" : "");
    }
    atomic_store(&self->offlineRender, offline);

    tGbStatus * status = gb_status(atomic_load(&self->statusSlot));

    if (status != NULL) {
        atomic_store(&status->offlineRender, offline ? 1 : 0);
    }
}

void gb_bridge_processing_started(tGbBridge * self) {
    // The block timeline starts again with the transport. Carrying it across a stop would only
    // matter for the first block after one - the model is behind real time by then and re-anchors
    // on its own - but starting clean says what is meant.
    capture_bridge_restart_timeline(&self->audio);
}

uint32_t gb_bridge_latency(tGbBridge * self) {
    // notes §54
    return atomic_load(&self->reportedLatency);
}

uint64_t gb_bridge_block_begin(tGbBridge * self, int32_t frames) {
    // notes §55
    uint64_t blockHostTime = capture_bridge_block_begin(&self->audio, frames);

    // notes §56
    if (gb_capturing(self)) {
        capture_bridge_observe_burst(&self->audio, frames);
    }
    return blockHostTime;
}

// ONE PARAMETER, ALREADY REDUCED TO ITS LAST POINT. Walking the host's queues is the wrapper's job
// because IParamValueQueue is a C++ interface; deciding what a value MEANS is this one's, and every
// route to a change - the panel, the host's generic control, an automation lane - arrives here.
void gb_bridge_parameter(tGbBridge * self, uint32_t id, double value, int32_t sampleOffset,
                         uint64_t blockHostTime) {
    if ((id >= GB_CC_BASE) && (id < (GB_CC_BASE + GB_CC_COUNT))) {
        if (self->instrument) {
            // The point's own offset, exactly as a note gets its own - a controller move
            // inside a block belongs where the host put it.
            gb_send_controller(self, id, value, capture_bridge_host_time(&self->audio, blockHostTime, sampleOffset));
        }
        return;
    }

    if (id == kParamTrim) {
        atomic_store(&self->trimGain, trim_gain(value));   // trim.h
    } else if (id == kParamDevice) {
        int wanted = gb_device_slot(value);

        if (wanted != atomic_load(&self->wantedDevice)) {
            // notes §57
            bool restoring = (atomic_exchange(&self->deviceParamSeen, true) == false)
                             && atomic_load(&self->savedDevicePending);

            if (!restoring) {
                atomic_store(&self->savedDevicePending, false);
                atomic_store(&self->outputChosen, true);
                atomic_store(&self->deviceChosenByHand, true);   // notes §72 - a fresh instance's first pick too
            }
            atomic_store(&self->wantedDevice, wanted);
            gb_request_device(self);       // signals the worker; opens nothing on this thread
        }
    } else if (id == kParamMidiDest) {
        int wanted = (int)(value * (double)(GB_MIDI_SLOTS - 1) + 0.5);

        // notes §76 - while a saved name is awaited, the host's re-sends of its stored slot are stale
        if (atomic_load(&self->midiNamePending)) {
            if (atomic_exchange(&self->midiParamSeen, true) == false) {
                atomic_store(&self->midiParamStale, wanted);
                return;
            }

            if (wanted == atomic_load(&self->midiParamStale)) {
                return;
            }
        }

        if (atomic_exchange(&self->midiNamePending, false)) {
            gb_publish_midi_waiting(self, false, NULL);
        }
        atomic_store(&self->midiDestination, wanted);
        // notes §58
    } else if (id == kParamMidiChannel) {
        atomic_store(&self->midiChannel, (int)(value * (double)(GB_CHANNEL_SLOTS - 1) + 0.5));
    } else if (id == kParamTestNote) {
        int note = (int)((value * 127.0) + 0.5);

        atomic_store(&self->testNote, (note < 0) ? 0 : ((note > 127) ? 127 : note));
        return;
    } else if (id == kParamOffsetMs) {
        atomic_store(&self->offsetMs, GB_OFFSET_MIN_MS + (value * (GB_OFFSET_MAX_MS - GB_OFFSET_MIN_MS)));

        // notes §59
        atomic_store(&self->lastOffsetChangeMs, capture_bridge_now_ms());
        atomic_store(&self->offsetDirty, true);
        gb_wake_worker(self);
    } else if (id == kParamExtraLatency) {
        atomic_store(&self->extraLatencyMs, value * GB_EXTRA_LATENCY_MAX_MS);

        // as the offset: settle, then tell the host once (notes §59)
        atomic_store(&self->lastOffsetChangeMs, capture_bridge_now_ms());
        atomic_store(&self->offsetDirty, true);
        gb_wake_worker(self);
    } else if (id == kParamPassOn) {
        atomic_store(&self->passOn, value >= 0.5);      // kept here only to be saved
    } else if (id == kParamRole) {
        int wanted = gb_role_of(value);

        if (wanted != atomic_exchange(&self->role, wanted)) {
            gb_request_device(self);       // params notes §6 - aligning holds no device
        }
    } else if (id == kParamSource) {
        int wanted = (value < 0.5) ? GB_SOURCE_DEVICE : GB_SOURCE_HOST;

        if (wanted != atomic_load(&self->captureSource)) {
            atomic_store(&self->captureSource, wanted);

            // notes §60
            gb_request_device(self);
        }
    } else if (id == kParamRate) {
        int index = (int)(value * (double)(gGbRateCount - 1) + 0.5);

        if (gGbRates[index] != atomic_exchange(&self->shownRate, gGbRates[index])) {
            atomic_store(&self->wantedRate, gGbRates[index]);
            gb_request_device(self);
        }
    } else if (id == kParamMode) {
        int wanted = (value < 0.5) ? 1 : 2;

        if ((uint32_t)wanted != self->audio.captureChannels) {
            atomic_store(&self->wantedChannels, wanted);
            gb_request_device(self);
        }
    } else if (id == kParamFirstChannel) {
        int wanted = (int)(value * (double)(GB_MAX_FIRST_CHANNEL - 1) + 0.5);

        if ((wanted != atomic_load(&self->appliedFirst)) || (atomic_load(&self->wantedFirstChannel) >= 0)) {
            atomic_store(&self->wantedFirstChannel, wanted);
            gb_request_device(self);
        }
    } else if (id == kParamFrames) {
        int index = (int)(value * (double)(gGbFrameCount - 1) + 0.5);

        if (gGbFrames[index] != atomic_exchange(&self->shownFrames, gGbFrames[index])) {     // notes §72
            atomic_store(&self->wantedFrames, gGbFrames[index]);
            gb_request_device(self);
        }
    }
}

// THE MEASURE BUTTON, which needs both halves of what the host delivered - see gbBridge.h.
void gb_bridge_measure_trigger(tGbBridge * self, bool sawPress, bool held) {
    // notes §61
    if (sawPress && !self->measureArmed && (self->measureState == eMeasureIdle)) {
        // notes §62
        gb_start_measurement(self);
    }
    self->measureArmed = held;
}

// notes §63
void gb_bridge_note(tGbBridge * self, tGbNoteKind kind, int16_t channel, int16_t pitch,
                    float value, int32_t sampleOffset, uint64_t blockHostTime) {
    int     destination = atomic_load(&self->midiDestination);
    uint8_t message[3];

    atomic_store(&self->lastNoteChannel, (int)(channel & 0x0F));

    if (kind == eGbNoteOn) {
        int velocity = (int)((value * 127.0f) + 0.5f);

        // A note-on at zero velocity is a note-off on the wire, and some devices treat the two
        // differently. Sending a real note-off is the safer of the two.
        if (velocity <= 0) {
            message[0] = (uint8_t)(0x80 | gb_channel_for(self, channel));
            message[1] = (uint8_t)(pitch & 0x7F);
            message[2] = 64;
        } else {
            message[0] = (uint8_t)(0x90 | gb_channel_for(self, channel));
            message[1] = (uint8_t)(pitch & 0x7F);
            message[2] = (uint8_t)((velocity > 127) ? 127 : velocity);
        }
    } else if (kind == eGbNoteOff) {
        int velocity = (int)((value * 127.0f) + 0.5f);

        message[0] = (uint8_t)(0x80 | gb_channel_for(self, channel));
        message[1] = (uint8_t)(pitch & 0x7F);
        message[2] = (uint8_t)((velocity < 0) ? 0 : ((velocity > 127) ? 127 : velocity));
    } else {
        message[0] = (uint8_t)(0xA0 | gb_channel_for(self, channel));
        message[1] = (uint8_t)(pitch & 0x7F);
        message[2] = (uint8_t)((value * 127.0f) + 0.5f);
    }
    // notes §64
    atomic_fetch_add(&self->eventsIn, 1);

    if (gb_midi_send_at(destination, message, 3,
                        capture_bridge_host_time(&self->audio, blockHostTime, sampleOffset))) {
        atomic_fetch_add(&self->eventsOut, 1);
    }
}

// notes §65
static void gb_render_from_host(tGbBridge * self, float ** out, const float *const * in,
                                int32_t inChannels, int32_t frames, uint64_t blockHostTime) {
    float trim = atomic_load(&self->trimGain);

    for (int c = 0; c < GB_CHANNELS; c++) {
        // A MONO SOURCE FEEDS BOTH SIDES, the same rule the device path applies on the way into the
        // ring - see the widen buffer in gb_capture_callback().
        const float * source = ((in != NULL) && (inChannels > 0))
                               ? in[(c < inChannels) ? c : (inChannels - 1)] : NULL;

        if (source == NULL) {
            memset(out[c], 0, (size_t)frames * sizeof(float));
            continue;
        }

        for (int32_t i = 0; i < frames; i++) {
            out[c][i] = source[i] * trim;
        }
    }

    // WAS THERE ANYTHING IN IT? A cheap test with an early exit, because the answer is the one
    // thing the panel cannot work out for itself and the one thing a user needs told - see
    // hostInputPresent in gbStatus.h.
    bool audible = false;

    for (int c = 0; (c < GB_CHANNELS) && !audible; c++) {
        for (int32_t i = 0; i < frames; i++) {
            if ((out[c][i] > 1.0e-6f) || (out[c][i] < -1.0e-6f)) {
                audible = true;
                break;
            }
        }
    }

    if (audible) {
        self->hostSilentFrames = 0;
    } else {
        self->hostSilentFrames += (uint64_t)frames;
    }
    // THE MEASUREMENT IS UNCHANGED, AND THAT IS THE POINT. It reads the OUTPUT buffer, which now
    // holds the host's input, so it times exactly the same round trip - note out, synth, interface,
    // host, here - without knowing the capture path underneath it has gone.
    gb_run_measurement(self, out, frames, blockHostTime, 0.0);

    tGbStatus * status = gb_status(atomic_load(&self->statusSlot));

    if (status != NULL) {
        // NO RING, SO NO RING FIGURES. A published zero would read as a starved buffer rather than
        // an absent one; the panel greys these, and these are the values it greys.
        atomic_store(&status->fillFrames, 0.0);
        atomic_store(&status->actualSamples,
                     (int)((atomic_load(&self->offsetMs) / 1000.0) * self->audio.hostRate));
        atomic_store(&status->measureTripNow, self->measureTrip);
        atomic_store(&status->measurePhase, (int)self->measureState);

        // TWO SECONDS, so a genuine gap between notes does not read as a broken routing while a
        // routing that never carries anything says so quickly enough to be useful.
        atomic_store(&status->hostInputPresent,
                     ((double)self->hostSilentFrames < (self->audio.hostRate * 2.0)) ? 1 : 0);
    }
    gb_publish_status(self, (const float *const *)out, frames, 0.0, 1.0f);
}

void gb_bridge_render(tGbBridge * self, float ** out, const float *const * in, int32_t inChannels,
                      int32_t frames, uint64_t blockHostTime) {
    // THE HOST-INPUT MODE TAKES NO LOCK AND NEEDS NONE. It touches no ring, no resampler and no
    // device - nothing the worker can be rebuilding underneath it - so the trylock below, and the
    // block of silence a failed trylock produces, would be cost for nothing.
    if (atomic_load(&self->captureSource) == GB_SOURCE_HOST) {
        gb_render_from_host(self, out, in, inChannels, frames, blockHostTime);
        return;
    }
    double fill = 0.0;

    if (!capture_bridge_render(&self->audio, out, frames, atomic_load(&self->trimGain), &fill)) {
        return;
    }
    gb_run_measurement(self, out, frames, blockHostTime, fill);

    {
        tGbStatus * status = gb_status(self->statusSlot);

        if (status != NULL) {
            // notes §67
            double actual   = capture_bridge_latency_measured(&self->audio, fill, self->audio.blockActualHostTime)
                              + (double)self->audio.burstBefore;

            if (self->instrument) {
                actual += (atomic_load(&self->offsetMs) / 1000.0) * self->audio.hostRate;
            }
            atomic_store(&status->actualSamples, (int)actual);

            // THE SAME NUMBER THE HOST WILL BE TOLD, averaged. Seeded rather than eased in from
            // zero: a fresh device would otherwise report a latency climbing out of nothing for
            // its first second, and every step of that is a compensation pass.
            double instant  = actual - ((atomic_load(&self->offsetMs) / 1000.0) * self->audio.hostRate);
            double prior    = atomic_load(&self->pipelineAvg);

            // notes §68
            double estimate = capture_bridge_latency_for_fill(&self->audio, self->audio.setpointFrames);
            double allow    = (double)((self->audio.observedMaxFrames > 0) ? self->audio.observedMaxFrames : self->audio.hostMaxFrames)
                              + ((double)self->audio.openDeviceFrames / ((self->audio.nominalRatio > 0.0) ? self->audio.nominalRatio : 1.0));

            if (instant > (estimate + allow)) {
                instant = estimate + allow;
            } else if (instant < (estimate - allow)) {
                instant = (estimate > allow) ? (estimate - allow) : estimate;
            }
            atomic_store(&self->pipelineAvg, (prior > 0.0)
                              ? (prior + ((instant - prior) * GB_PIPELINE_SMOOTH))
                              : instant);

            // notes §69
            atomic_store(&status->measureTripNow, self->measureTrip);
            atomic_store(&status->measurePhase, (int)self->measureState);
        }
    }
    gb_publish_status(self, (const float *const *)out, frames, fill, 1.0f);

    capture_bridge_render_done(&self->audio);
}

// notes §79 - false: nothing played it, so the host keeps its sound
bool gb_bridge_play(tGbBridge * self, const float *const * in, int32_t inChannels, int32_t frames) {
    double        fill              = 0.0;
    float         gain              = atomic_load(&self->trimGain);

    if (  atomic_load(&self->offlineRender) || (in == NULL) || (inChannels < 1) || (in[0] == NULL)
       || !self->audio.plays
       || !capture_bridge_play(&self->audio, in, (uint32_t)inChannels, frames, gain, &fill)) {
        return false;
    }
    const float * both[GB_CHANNELS] = {in[0], ((inChannels > 1) && (in[1] != NULL)) ? in[1] : in[0]};

    gb_publish_status(self, both, frames, fill, gain);
    return true;
}
