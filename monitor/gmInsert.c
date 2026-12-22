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
// Notes: Docs/code-notes/gmInsert.c.md - "// notes §k" refers there.

// notes §1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "gmInsert.h"

#define GM_SETTINGS_DIR       "Library/Application Support/GenBridge Monitor"
#define GM_LOADING_FILE       "plugin-loading.txt"

// notes §3 - Helix Native, the first plug-in the monitor had, keeps the file it always had
#define HELIX_TYPE            'aumf'
#define HELIX_SUBTYPE         '6HPA'
#define HELIX_MAKER           'LSIX'
#define HELIX_STATE           "helix-native.plist"

static AudioUnit gUnit       = NULL;
static tGmPlugin gOpen       = {0};        // which one that is
static void      (*gClosing)(void) = NULL;
static bool      gSettling   = false;      // notes §5

// The audio thread's, between AudioUnitRender() and the unit pulling its input
static float *   gInLeft     = NULL;
static float *   gInRight    = NULL;
static Float64   gSampleTime = 0.0;

static AudioComponent find_component(const tGmPlugin * plugin) {
    AudioComponentDescription desc = {
        .componentType         = plugin->type,
        .componentSubType      = plugin->subType,
        .componentManufacturer = plugin->maker,
    };

    return gm_insert_chosen(plugin) ? AudioComponentFindNext(NULL, &desc) : NULL;
}

bool gm_insert_chosen(const tGmPlugin * plugin) {
    return plugin->type != 0;
}

bool gm_insert_available(const tGmPlugin * plugin) {
    return find_component(plugin) != NULL;
}

static int by_name(const void * a, const void * b) {
    return strcasecmp(((const tGmPlugin *)a)->name, ((const tGmPlugin *)b)->name);
}

// notes §1
int gm_insert_list(tGmPlugin * out, int max) {
    static const OSType kTypes[] = {kAudioUnitType_Effect, kAudioUnitType_MusicEffect};
    int                 n        = 0;

    for (size_t t = 0; t < (sizeof(kTypes) / sizeof(kTypes[0])); t++) {
        AudioComponentDescription wanted    = {.componentType = kTypes[t]};
        AudioComponent            component = NULL;

        while ((n < max) && ((component = AudioComponentFindNext(component, &wanted)) != NULL)) {
            AudioComponentDescription desc;
            CFStringRef               name = NULL;

            if (  (AudioComponentGetDescription(component, &desc) != noErr)
               || ((desc.componentFlags & kAudioComponentFlag_RequiresAsyncInstantiation) != 0)) {
                continue;
            }
            out[n] = (tGmPlugin){
                .type = desc.componentType, .subType = desc.componentSubType, .maker = desc.componentManufacturer
            };

            if ((AudioComponentCopyName(component, &name) == noErr) && (name != NULL)) {
                (void)CFStringGetCString(name, out[n].name, sizeof(out[n].name), kCFStringEncodingUTF8);
                CFRelease(name);
            }

            if (out[n].name[0] != '\0') {
                n++;
            }
        }
    }
    qsort(out, (size_t)n, sizeof(out[0]), by_name);
    return n;
}

bool gm_insert_is_open(void) {
    return gUnit != NULL;
}

AudioUnit gm_insert_unit(void) {
    return gUnit;
}

void gm_insert_on_close(void ( *closing )(void)) {
    gClosing = closing;
}

static void path_of(char * out, size_t len, const char * file) {
    const char * home = getenv("HOME");

    snprintf(out, len, "%s/%s/%s", (home != NULL) ? home : "", GM_SETTINGS_DIR, file);
}

// notes §3 - one file a plug-in, named by its registration in hex, since the codes may hold any character
static void state_path(char * out, size_t len) {
    char file[64];

    if ((gOpen.type == HELIX_TYPE) && (gOpen.subType == HELIX_SUBTYPE) && (gOpen.maker == HELIX_MAKER)) {
        snprintf(file, sizeof(file), "%s", HELIX_STATE);
    } else {
        snprintf(file, sizeof(file), "plugin-%08x-%08x-%08x.plist", gOpen.type, gOpen.subType, gOpen.maker);
    }
    path_of(out, len, file);
}

// notes §5
static void mark_loading(const tGmPlugin * plugin) {
    char   path[1200];
    FILE * f;

    path_of(path, sizeof(path), GM_LOADING_FILE);

    if (plugin == NULL) {
        remove(path);
        return;
    }
    f = fopen(path, "w");

    if (f != NULL) {
        fprintf(f, "%08x %08x %08x\n%s\n", plugin->type, plugin->subType, plugin->maker, plugin->name);
        fclose(f);
    }
}

bool gm_insert_crashed(tGmPlugin * plugin) {
    char   path[1200];
    FILE * f;

    memset(plugin, 0, sizeof(*plugin));
    path_of(path, sizeof(path), GM_LOADING_FILE);
    f = fopen(path, "r");

    if (f == NULL) {
        return false;
    }
    bool   read = fscanf(f, "%8x %8x %8x ", &plugin->type, &plugin->subType, &plugin->maker) == 3;

    if (read && (fgets(plugin->name, sizeof(plugin->name), f) != NULL)) {
        plugin->name[strcspn(plugin->name, "\r\n")] = '\0';
    }
    fclose(f);
    remove(path);
    return read;
}

// notes §3
static void save_state(void) {
    CFPropertyListRef plist = NULL;
    UInt32            size  = sizeof(plist);

    if (  (AudioUnitGetProperty(gUnit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &plist, &size) != noErr)
       || (plist == NULL)) {
        return;
    }
    CFDataRef         data  = CFPropertyListCreateData(NULL, plist, kCFPropertyListBinaryFormat_v1_0, 0, NULL);

    CFRelease(plist);

    if (data == NULL) {
        return;
    }
    char              path[1200];
    FILE *            f;

    state_path(path, sizeof(path));
    f = fopen(path, "wb");

    if (f != NULL) {
        fwrite(CFDataGetBytePtr(data), 1, (size_t)CFDataGetLength(data), f);
        fclose(f);
    }
    CFRelease(data);
}

static void restore_state(void) {
    char              path[1200];
    FILE *            f;

    state_path(path, sizeof(path));
    f = fopen(path, "rb");

    if (f == NULL) {
        return;
    }
    fseek(f, 0, SEEK_END);
    long              size  = ftell(f);

    fseek(f, 0, SEEK_SET);

    if (size <= 0) {
        fclose(f);
        return;
    }
    UInt8 *           bytes = (UInt8 *)malloc((size_t)size);

    if ((bytes == NULL) || (fread(bytes, 1, (size_t)size, f) != (size_t)size)) {
        free(bytes);
        fclose(f);
        return;
    }
    fclose(f);

    CFDataRef         data  = CFDataCreate(NULL, bytes, size);
    CFPropertyListRef plist = (data != NULL) ? CFPropertyListCreateWithData(NULL, data, kCFPropertyListImmutable, NULL, NULL)
                              : NULL;

    if (plist != NULL) {
        AudioUnitSetProperty(gUnit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &plist, sizeof(plist));
        CFRelease(plist);
    }

    if (data != NULL) {
        CFRelease(data);
    }
    free(bytes);
}

// notes §2 - the unit pulls the monitor's audio from here
static OSStatus render_input(void * refCon, AudioUnitRenderActionFlags * flags, const AudioTimeStamp * when,
                             UInt32 bus, UInt32 frames, AudioBufferList * data) {
    (void)refCon;
    (void)flags;
    (void)when;
    (void)bus;

    float * source[2] = {gInLeft, gInRight};

    for (UInt32 b = 0; (b < data->mNumberBuffers) && (b < 2); b++) {
        if (source[b] == NULL) {
            memset(data->mBuffers[b].mData, 0, frames * sizeof(float));
        } else if (data->mBuffers[b].mData != source[b]) {   // an in-place unit hands back our own buffers
            memcpy(data->mBuffers[b].mData, source[b], frames * sizeof(float));
        }
    }

    return noErr;
}

static bool set_property(AudioUnitPropertyID id, AudioUnitScope scope, const void * data, UInt32 size) {
    return AudioUnitSetProperty(gUnit, id, scope, 0, data, size) == noErr;
}

static bool open_failed(void) {
    if (gUnit != NULL) {
        AudioComponentInstanceDispose(gUnit);
    }
    gUnit = NULL;
    mark_loading(NULL);
    return false;
}

bool gm_insert_open(const tGmPlugin * plugin, double rate, uint32_t maxFrames) {
    AudioComponent              component = find_component(plugin);

    gm_insert_close();

    if (component == NULL) {
        return false;
    }
    mark_loading(plugin);

    if (AudioComponentInstanceNew(component, &gUnit) != noErr) {
        gUnit = NULL;
        return open_failed();
    }
    gOpen       = *plugin;
    // Stereo, 32-bit float, one buffer a channel - the AU canonical format, at the output's rate
    AudioStreamBasicDescription format    = {
        .mSampleRate       = rate,
        .mFormatID         = kAudioFormatLinearPCM,
        .mFormatFlags      = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved,
        .mBytesPerPacket   = sizeof(float),
        .mFramesPerPacket  =                                                                     1,
        .mBytesPerFrame    = sizeof(float),
        .mChannelsPerFrame =                                                                     2,
        .mBitsPerChannel   =                                                                    32,
    };
    UInt32                      max       = maxFrames;
    AURenderCallbackStruct      callback  = {.inputProc = render_input, .inputProcRefCon = NULL};

    if (  !set_property(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, &format, sizeof(format))
       || !set_property(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, &format, sizeof(format))
       || !set_property(kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, &max, sizeof(max))
       || !set_property(kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, &callback, sizeof(callback))
       || (AudioUnitInitialize(gUnit) != noErr)) {
        return open_failed();
    }
    restore_state();
    gSampleTime = 0.0;
    gSettling   = true;
    return true;
}

void gm_insert_settled(void) {
    if (gSettling) {
        gSettling = false;
        mark_loading(NULL);
    }
}

double gm_insert_latency(void) {
    Float64 seconds = 0.0;
    UInt32  size    = sizeof(seconds);

    if (  (gUnit == NULL)
       || (AudioUnitGetProperty(gUnit, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &seconds, &size) != noErr)) {
        return 0.0;
    }
    return seconds;
}

void gm_insert_close(void) {
    if (gUnit == NULL) {
        return;
    }

    if (gClosing != NULL) {
        gClosing();
    }
    save_state();
    AudioUnitUninitialize(gUnit);
    AudioComponentInstanceDispose(gUnit);
    gUnit = NULL;
    gm_insert_settled();
}

void gm_insert_process(float * left, float * right, uint32_t frames) {
    AudioUnit                  unit  = gUnit;

    if (unit == NULL) {
        return;
    }
    struct {
        AudioBufferList list;
        AudioBuffer     second;
    }                          buffers;
    AudioUnitRenderActionFlags flags = 0;
    AudioTimeStamp             when  = {.mSampleTime = gSampleTime, .mFlags = kAudioTimeStampSampleTimeValid};

    gInLeft                     = left;
    gInRight                    = right;
    buffers.list.mNumberBuffers = 2;
    buffers.list.mBuffers[0]    = (AudioBuffer){
        1, frames * sizeof(float), left
    };
    buffers.list.mBuffers[1]    = (AudioBuffer){
        1, frames * sizeof(float), right
    };

    // notes §2 - on failure the block passes dry rather than silent
    (void)AudioUnitRender(unit, &flags, &when, 0, frames, &buffers.list);
    gSampleTime                += frames;
}
