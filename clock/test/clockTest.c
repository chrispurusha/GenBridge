/*
 * GenBridge Clock - its checks: the driver loaded by hand, or the installed one through the Mac's sound service.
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

//   clockTest <bundle>      loads the driver itself: nothing is installed and nothing is heard
//   clockTest --installed   plays silence to the installed one for a few seconds and measures its time
//   clockTest --loop        and listens to its return (macOS may ask for the microphone)

#include <CoreAudio/AudioServerPlugIn.h>
#include <CoreAudio/CoreAudio.h>
#include <mach/mach_time.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gbClock.h"

#define BLOCK     (256)
#define CYCLES    (4096)

static AudioServerPlugInDriverRef gDriver;
static bool                       gAbsent;     // not in the Mac's device list, or not yet: exit code 3
static int                        gFailed;
static AudioObjectID              gAsked[8];
static UInt64                     gAction[8];
static int                        gAsks;
static CFPropertyListRef          gKept;       // what the driver stored

static void check(const char * what, bool good) {
    printf("  %-66s %s\n", what, good ? "ok" : "FAILED");
    gFailed += good ? 0 : 1;
}

static AudioObjectPropertyAddress at(AudioObjectPropertySelector selector, AudioObjectPropertyScope scope) {
    return (AudioObjectPropertyAddress){
        selector, scope, kAudioObjectPropertyElementMain
    };
}

// ---- the host's half, as little as the driver uses

static OSStatus host_changed(AudioServerPlugInHostRef host, AudioObjectID object, UInt32 count, const AudioObjectPropertyAddress * list) {
    (void)host;
    (void)object;
    (void)count;
    (void)list;
    return noErr;
}

static OSStatus host_read(AudioServerPlugInHostRef host, CFStringRef key, CFPropertyListRef * out) {
    (void)host;
    (void)key;
    *out = (gKept != NULL) ? CFRetain(gKept) : NULL;
    return (gKept != NULL) ? noErr : 1;
}

static OSStatus host_write(AudioServerPlugInHostRef host, CFStringRef key, CFPropertyListRef data) {
    (void)host;
    (void)key;
    gKept = CFRetain(data);
    return noErr;
}

static OSStatus host_delete(AudioServerPlugInHostRef host, CFStringRef key) {
    (void)host;
    (void)key;
    return noErr;
}

static OSStatus host_asked(AudioServerPlugInHostRef host, AudioObjectID object, UInt64 action, void * info) {
    (void)host;
    (void)info;

    if (gAsks < 8) {
        gAsked[gAsks]    = object;
        gAction[gAsks++] = action;
    }
    return noErr;
}

static AudioServerPlugInHostInterface gHost = {host_changed, host_read, host_write, host_delete, host_asked};

static void answer_asks(void) {
    for (int i = 0; i < gAsks; i++) {
        (*gDriver)->PerformDeviceConfigurationChange(gDriver, gAsked[i], gAction[i], NULL);
    }

    gAsks = 0;
}

static AudioObjectID found(const char * uid) {
    AudioObjectPropertyAddress address = at(kAudioPlugInPropertyTranslateUIDToDevice, kAudioObjectPropertyScopeGlobal);
    CFStringRef                text    = CFStringCreateWithCString(NULL, uid, kCFStringEncodingUTF8);
    AudioObjectID              device  = 0;
    UInt32                     used    = 0;

    (*gDriver)->GetPropertyData(gDriver, kAudioObjectPlugInObject, 0, &address, sizeof(text), &text, sizeof(device), &used, &device);
    CFRelease(text);
    return device;
}

static double rate_of(AudioObjectID device) {
    AudioObjectPropertyAddress address = at(kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal);
    Float64                    rate    = 0.0;
    UInt32                     used    = 0;

    (*gDriver)->GetPropertyData(gDriver, device, 0, &address, 0, NULL, sizeof(rate), &used, &rate);
    return rate;
}

static OSStatus set_rate(AudioObjectID device, double rate) {
    AudioObjectPropertyAddress address = at(kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal);

    return (*gDriver)->SetPropertyData(gDriver, device, 0, &address, 0, NULL, sizeof(rate), &rate);
}

static AudioStreamBasicDescription format_of(AudioObjectID stream) {
    AudioObjectPropertyAddress  address = at(kAudioStreamPropertyPhysicalFormat, kAudioObjectPropertyScopeGlobal);
    AudioStreamBasicDescription format  = {0};
    UInt32                      used    = 0;

    (*gDriver)->GetPropertyData(gDriver, stream, 0, &address, 0, NULL, sizeof(format), &used, &format);
    return format;
}

static OSStatus set_channels(AudioObjectID stream, UInt32 channels) {
    AudioObjectPropertyAddress  address = at(kAudioStreamPropertyPhysicalFormat, kAudioObjectPropertyScopeGlobal);
    AudioStreamBasicDescription format  = format_of(stream);

    format.mChannelsPerFrame = channels;
    format.mBytesPerFrame    = channels * (UInt32)sizeof(float);
    format.mBytesPerPacket   = format.mBytesPerFrame;
    return (*gDriver)->SetPropertyData(gDriver, stream, 0, &address, 0, NULL, sizeof(format), &format);
}

static UInt32 stream_of(AudioObjectID device, AudioObjectPropertyScope scope) {
    AudioObjectPropertyAddress address = at(kAudioDevicePropertyStreams, scope);
    AudioObjectID              stream  = 0;
    UInt32                     used    = 0;

    (*gDriver)->GetPropertyData(gDriver, device, 0, &address, 0, NULL, sizeof(stream), &used, &stream);
    return (used == sizeof(stream)) ? stream : 0;
}

static bool complete(AudioObjectID object, const UInt32 * wanted, size_t count) {
    bool all = true;

    for (size_t i = 0; i < count; i++) {
        AudioObjectPropertyAddress address = at(wanted[i], kAudioObjectPropertyScopeGlobal);
        UInt32                     size    = 0;
        UInt32                     used    = 0;
        char                       room[1024];
        bool                       good    = (*gDriver)->HasProperty(gDriver, object, 0, &address)
                                             && ((*gDriver)->GetPropertyDataSize(gDriver, object, 0, &address, 0, NULL, &size) == noErr) && (size <= sizeof(room))
                                             && ((*gDriver)->GetPropertyData(gDriver, object, 0, &address, 0, NULL, size, &used, room) == noErr) && (used == size);

        if (!good) {
            printf("    object %u lacks %c%c%c%c\n", object, wanted[i] >> 24, wanted[i] >> 16, wanted[i] >> 8, wanted[i]);
            all = false;
        }
    }

    return all;
}

static void play(AudioObjectID device, UInt64 frame, float(*samples)[GB_CLOCK_CHANNELS], UInt32 frames) {
    AudioServerPlugInIOCycleInfo cycle;

    memset(&cycle, 0, sizeof(cycle));
    cycle.mOutputTime.mSampleTime = (Float64)frame;
    (*gDriver)->DoIOOperation(gDriver, device, 0, 0, kAudioServerPlugInIOOperationWriteMix, frames, &cycle, samples, NULL);
}

static void hear(AudioObjectID device, UInt64 frame, float(*samples)[GB_CLOCK_CHANNELS], UInt32 frames) {
    AudioServerPlugInIOCycleInfo cycle;

    memset(&cycle, 0, sizeof(cycle));
    cycle.mInputTime.mSampleTime = (Float64)frame;
    (*gDriver)->DoIOOperation(gDriver, device, 0, 0, kAudioServerPlugInIOOperationReadInput, frames, &cycle, samples, NULL);
}

static float sample_at(UInt64 frame, int channel) {
    return (float)(((frame * 8u) + (UInt64)channel) % 1000003u) + 1.0f;
}

static void fill(float(*samples)[GB_CLOCK_CHANNELS], UInt64 frame, UInt32 frames) {
    for (UInt32 i = 0; i < frames; i++) {
        for (int c = 0; c < GB_CLOCK_CHANNELS; c++) {
            samples[i][c] = sample_at(frame + i, c);
        }
    }
}

static bool silent(float(*samples)[GB_CLOCK_CHANNELS], UInt32 frames) {
    for (UInt32 i = 0; i < frames; i++) {
        for (int c = 0; c < GB_CLOCK_CHANNELS; c++) {
            if (samples[i][c] != 0.0f) {
                return false;
            }
        }
    }

    return true;
}

typedef struct {
    Float64 frame;
    UInt64  host;
    UInt64  seed;
} tStamp;

static tStamp stamp_of(AudioObjectID device) {
    tStamp stamp;

    (*gDriver)->GetZeroTimeStamp(gDriver, device, 0, &stamp.frame, &stamp.host, &stamp.seed);
    return stamp;
}

// Two threads in real time, each at its own block size, as the sound service runs the two devices
typedef struct {
    AudioObjectID device;
    UInt64        first;
    UInt64        frames;
    UInt32        block;
    int           lead;      // frames ahead (playing) or behind (listening) of now
    UInt64        began;
    double        ticks;
    UInt64        wrong;
    UInt64        heard;
} tRunner;

static void * playing(void * user) {
    tRunner * run = user;
    float     samples[1024][GB_CLOCK_CHANNELS];

    for (UInt64 done = 0; done < run->frames; done += run->block) {
        fill(samples, run->first + done, run->block);
        mach_wait_until(run->began + (UInt64)((double)done * run->ticks));
        play(run->device, run->first + done, samples, run->block);
    }

    return NULL;
}

static void * hearing(void * user) {
    tRunner * run = user;
    float     samples[1024][GB_CLOCK_CHANNELS];

    for (UInt64 done = 0; done < run->frames; done += run->block) {
        mach_wait_until(run->began + (UInt64)((double)(done + (UInt64)run->lead) * run->ticks));
        hear(run->device, run->first + done, samples, run->block);

        for (UInt32 i = 0; i < run->block; i++) {
            bool any = samples[i][0] != 0.0f;

            run->heard += any ? 1 : 0;

            for (int c = 0; any && (c < GB_CLOCK_CHANNELS); c++) {
                run->wrong += (samples[i][c] != sample_at(run->first + done + i, c)) ? 1 : 0;
            }
        }
    }

    return NULL;
}

static bool load(const char * path) {
    CFURLRef        url   = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), true);
    CFPlugInRef     plug  = CFPlugInCreate(NULL, url);
    CFArrayRef      list  = (plug != NULL) ? CFPlugInFindFactoriesForPlugInTypeInPlugIn(kAudioServerPlugInTypeUUID, plug) : NULL;
    IUnknownVTbl ** maker = ((list != NULL) && (CFArrayGetCount(list) == 1))
                            ? CFPlugInInstanceCreate(NULL, CFArrayGetValueAtIndex(list, 0), kAudioServerPlugInTypeUUID) : NULL;

    if (list != NULL) {
        CFRelease(list);
    }
    CFRelease(url);
    return (maker != NULL) && ((*maker)->QueryInterface(maker, CFUUIDGetUUIDBytes(kAudioServerPlugInDriverInterfaceUUID), (LPVOID *)&gDriver) == S_OK);
}

// Requests no sane host makes: any object, scope and size, in room of exactly that size. It answers or refuses, and never writes past it
static bool survives_nonsense(void) {
    static const UInt32 kAsked[] = {
        'bcls', 'clas', 'stdv', 'lnam', 'lmak', 'uid ', 'muid', 'tran', 'ownd', 'stm#', 'ctrl', 'akin', 'clkd', 'livn', 'goin', 'dflt', 'sflt',
        'ltnc', 'saft', 'hidn', 'ring', 'nsrt', 'nsr#', 'dch2', 'srnd', 'clok', 'cstb', 'fwvn', 'sact', 'sdir', 'term', 'schn', 'sfmt', 'pft ',
        'sfma', 'pfta', 'dev#', 'uidd', 'rsrc', 'box#', 'uidb', 'zzzz', 0
    };
    static const UInt32 kScope[] = {'glob', 'inpt', 'outp', 'ptru', '****', 7};
    UInt32              seed     = 1;

    for (int i = 0; i < 200000; i++) {
        seed = (seed * 1664525u) + 1013904223u;

        const UInt32               pick    = seed >> 8;
        AudioObjectPropertyAddress address = {kAsked[pick % (sizeof(kAsked) / sizeof(kAsked[0]))], kScope[(pick >> 7) % 6], (pick >> 10) % 3};
        const AudioObjectID        object  = (pick >> 12) % 9;
        const UInt32               size    = ((pick >> 16) % 5 == 0) ? 512 : ((pick >> 16) % 61);
        UInt32                     used    = 0;
        unsigned char *            room    = malloc((size > 0) ? size : 1);
        Boolean                    can     = false;

        (*gDriver)->HasProperty(gDriver, object, 0, &address);
        (*gDriver)->IsPropertySettable(gDriver, object, 0, &address, &can);
        (*gDriver)->GetPropertyDataSize(gDriver, object, 0, &address, 0, NULL, &used);
        used = 0;

        const OSStatus             result  = (*gDriver)->GetPropertyData(gDriver, object, 0, &address, 0, NULL, size, &used, room);

        if ((result == noErr) && (used > size)) {
            free(room);
            return false;
        }
        memset(room, (int)(pick & 0xFF), size);

        (*gDriver)->SetPropertyData(gDriver, object, 0, &address, 0, NULL, size, room);
        free(room);
    }

    return true;
}

static void test_bundle(const char * path) {
    static const UInt32 kDevice[] = {
        'bcls', 'clas', 'stdv', 'lnam', 'lmak', 'uid ', 'muid', 'tran', 'ownd', 'stm#', 'ctrl', 'akin', 'clkd', 'livn', 'goin', 'dflt', 'sflt',
        'ltnc', 'saft', 'hidn', 'ring', 'nsrt', 'nsr#', 'dch2', 'srnd', 'clok', 'cstb', 'fwvn'
    };
    static const UInt32 kStream[] = {'bcls', 'clas', 'stdv', 'ownd', 'sact', 'sdir', 'term', 'schn', 'ltnc', 'sfmt', 'pft ', 'sfma', 'pfta'};
    static float        played[BLOCK][GB_CLOCK_CHANNELS];
    static float        heard[BLOCK][GB_CLOCK_CHANNELS];

    printf("GenBridge Clock, loaded from %s\n", path);
    check("the bundle gives the driver interface", load(path));

    if (gDriver == NULL) {
        return;
    }
    (*gDriver)->Initialize(gDriver, &gHost);

    AudioObjectID       clock     = found(GB_CLOCK_UID);
    AudioObjectID       back      = found(GB_CLOCK_RETURN_UID);

    check("both devices are found by their UIDs, and no other", (clock != 0) && (back != 0) && (clock != back) && (found("nothing") == 0));

    UInt32              out       = stream_of(clock, kAudioObjectPropertyScopeOutput);
    UInt32              in        = stream_of(back, kAudioObjectPropertyScopeInput);

    check(  "the clock only plays, and its return only listens", (out != 0) && (in != 0) && (stream_of(clock, kAudioObjectPropertyScopeInput) == 0)
         && (stream_of(back, kAudioObjectPropertyScopeOutput) == 0));
    check(  "every property two devices and two streams need is there", complete(clock, kDevice, sizeof(kDevice) / 4) && complete(back, kDevice, sizeof(kDevice) / 4)
         && complete(out, kStream, sizeof(kStream) / 4) && complete(in, kStream, sizeof(kStream) / 4));

    check("nonsense asked of it is refused, and nothing is written past the room given", survives_nonsense() && (gAsks == 0));

    // ---- rates
    check("a rate it lacks is refused", set_rate(clock, 12345.0) != noErr);
    check("its return refuses to be given a rate, so a listener cannot move the DAW", (set_rate(back, 96000.0) != noErr) && (gAsks == 0));
    set_rate(clock, 96000.0);
    check("a rate asked of the clock is asked of both", gAsks == 2);
    answer_asks();
    check("and both then have it", (rate_of(clock) == 96000.0) && (rate_of(back) == 96000.0));
    set_rate(clock, 48000.0);
    answer_asks();

    // ---- channels: notes §5
    check("it starts with one stereo pair, and its return too", (format_of(out).mChannelsPerFrame == 2) && (format_of(in).mChannelsPerFrame == 2));

    float                     pair[BLOCK * 2], back_pair[(BLOCK * 2) + 1];

    (*gDriver)->StartIO(gDriver, clock, 0);
    (*gDriver)->StartIO(gDriver, back, 0);

    const UInt64              from      = (UInt64)stamp_of(clock).frame;

    for (int i = 0; i < (BLOCK * 2); i++) {
        pair[i] = (float)(i + 1);
    }

    back_pair[BLOCK * 2] = -1.0f;
    play(clock, from, (void *)pair, BLOCK);
    hear(back, from, (void *)back_pair, BLOCK);
    check("a pair played is the pair heard, and nothing past it is touched", (memcmp(pair, back_pair, sizeof(pair)) == 0) && (back_pair[BLOCK * 2] == -1.0f));
    (*gDriver)->StopIO(gDriver, clock, 0);
    (*gDriver)->StopIO(gDriver, back, 0);

    check("other numbers of channels are refused, and its return's cannot be set", (set_channels(out, 6) != noErr) && (set_channels(in, 8) != noErr) && (gAsks == 0));
    check("8 are there to be chosen, for both", (set_channels(out, 8) == noErr) && (gAsks == 2));
    answer_asks();
    check("and both then have them, at the same rate", (format_of(out).mChannelsPerFrame == 8) && (format_of(in).mChannelsPerFrame == 8) && (rate_of(clock) == 48000.0));
    set_rate(clock, 96000.0);
    answer_asks();
    check("a change of rate keeps them", (format_of(out).mChannelsPerFrame == 8) && (format_of(in).mChannelsPerFrame == 8));
    set_rate(clock, 48000.0);
    answer_asks();
    set_channels(out, 2);
    answer_asks();
    check("and back to 2", format_of(out).mChannelsPerFrame == 2);

    SInt32                    kept      = 0;

    check("the choice is stored", (gKept != NULL) && CFNumberGetValue(gKept, kCFNumberSInt32Type, &kept) && (kept == 2));
    kept  = 5;
    gKept = CFNumberCreate(NULL, kCFNumberSInt32Type, &kept);
    (*gDriver)->Initialize(gDriver, &gHost);
    gKept = CFSTR("8");
    (*gDriver)->Initialize(gDriver, &gHost);
    check("anything else found stored is ignored", format_of(out).mChannelsPerFrame == 2);
    kept  = 8;
    gKept = CFNumberCreate(NULL, kCFNumberSInt32Type, &kept);
    (*gDriver)->Initialize(gDriver, &gHost);
    check("8 stored are there at the next start of the Mac", (format_of(out).mChannelsPerFrame == 8) && (format_of(in).mChannelsPerFrame == 8));

    // ---- the sound, all 8 from here
    (*gDriver)->StartIO(gDriver, clock, 0);
    (*gDriver)->StartIO(gDriver, back, 0);

    UInt64                    first     = (UInt64)stamp_of(clock).frame;
    bool                      same      = true;

    for (UInt64 block = 0; block < 1000; block++) {
        fill(played, first + (block * BLOCK), BLOCK);
        play(clock, first + (block * BLOCK), played, BLOCK);
        hear(back, first + (block * BLOCK), heard, BLOCK);
        same = same && (memcmp(played, heard, sizeof(played)) == 0);
    }

    check("what is played is heard, bit for bit", same);

    bool                      quiet     = true;

    for (UInt64 block = 1000; block < 2000; block++) {
        hear(back, first + (block * BLOCK), heard, BLOCK);
        quiet = quiet && silent(heard, BLOCK);
    }

    check("when the DAW stops there is silence, not the last second again", quiet);
    hear(back, first, heard, BLOCK);
    check("nor is what was written over heard as if it were old", silent(heard, BLOCK));

    // ---- its time
    tStamp                    one       = stamp_of(clock);
    tStamp                    two       = stamp_of(back);

    check("the two are on one clock", (one.seed == two.seed) && (fmod(two.frame - one.frame, 16384.0) == 0.0));

    mach_timebase_info_data_t base;

    mach_timebase_info(&base);

    double                    per_frame = (1.0e9 * (double)base.denom) / (double)base.numer / 48000.0;
    double                    worst     = 0.0;
    int                       steps     = 0;
    tStamp                    now       = one;

    for (int i = 0; i < 3000; i++) {
        usleep(1000 + (useconds_t)(i % 7) * 100);       // asked at odd moments, as it is

        tStamp next = stamp_of((i & 1) ? back : clock);

        steps += (next.frame != now.frame) ? 1 : 0;
        now    = next;
        worst  = fmax(worst, fabs(((double)(now.host - one.host) / per_frame) - (now.frame - one.frame)));
    }

    printf("    %d periods: at most %.5f of a sample from a straight line\n", steps, worst);
    check("its time runs straight, whenever it is asked", (steps >= 8) && (worst < 0.01) && (now.seed == one.seed));

    // ---- two threads at once
    pthread_t                 threads[2];
    UInt64                    start     = (UInt64)now.frame + 65536u;
    UInt64                    began     = mach_absolute_time() + (UInt64)(4800.0 * per_frame);
    tRunner                   player    = {.device = clock, .first = start, .frames = 48000u * 4u, .block = 512, .began = began, .ticks = per_frame};
    tRunner                   listener  = {.device = back, .first = start, .frames = 48000u * 4u, .block = 64, .lead = 1024, .began = began, .ticks = per_frame};

    pthread_create(&threads[0], NULL, playing, &player);
    pthread_create(&threads[1], NULL, hearing, &listener);
    pthread_join(threads[0], NULL);
    pthread_join(threads[1], NULL);
    printf("    4 s of 512 against 64: %llu of %llu frames heard, %llu wrong\n", listener.heard, listener.frames, listener.wrong);
    check("played and heard on two threads, nothing wrong is ever heard", (listener.wrong == 0) && (listener.heard > (listener.frames * 99u / 100u)));

    // ---- a change of rate with the return still running
    (*gDriver)->StopIO(gDriver, clock, 0);
    now = stamp_of(back);
    set_rate(clock, 44100.0);
    answer_asks();
    (*gDriver)->StartIO(gDriver, clock, 0);
    two = stamp_of(back);
    check("a change of rate says so, and frames never go back", (two.seed != now.seed) && (two.frame > now.frame));
    usleep(500000);
    now = stamp_of(clock);
    check(  "and it then runs at the new rate", (now.seed == two.seed)
         && (fabs(((double)(now.host - two.host) / (per_frame * 48000.0 / 44100.0)) - (now.frame - two.frame)) < 0.01));
    (*gDriver)->StopIO(gDriver, clock, 0);
    (*gDriver)->StopIO(gDriver, back, 0);
    (*gDriver)->StartIO(gDriver, back, 0);
    check("starting afresh never uses a frame twice", stamp_of(back).frame > now.frame);
    (*gDriver)->StopIO(gDriver, back, 0);
}

// ---- the installed one

typedef struct {
    double       frame[CYCLES];
    double       host[CYCLES];
    double       woke[CYCLES];
    _Atomic int  count;
    _Atomic long sound;
} tSeen;

static tSeen gOut;
static tSeen gIn;

static OSStatus cycle_out(AudioObjectID device, const AudioTimeStamp * now, const AudioBufferList * in, const AudioTimeStamp * inTime, AudioBufferList * out,
                          const AudioTimeStamp * outTime, void * user) {
    (void)device;
    (void)now;
    (void)in;
    (void)inTime;
    (void)user;
    int at = atomic_load(&gOut.count);

    for (UInt32 b = 0; b < out->mNumberBuffers; b++) {
        float * samples = out->mBuffers[b].mData;

        for (UInt32 i = 0; i < out->mBuffers[b].mDataByteSize / sizeof(float); i++) {
            samples[i] = 0.25f;     // heard by nobody: only its own return
        }
    }

    if (at < CYCLES) {
        gOut.frame[at] = outTime->mSampleTime;
        gOut.host[at]  = (double)outTime->mHostTime;
        gOut.woke[at]  = (double)mach_absolute_time();
        atomic_store(&gOut.count, at + 1);
    }
    return noErr;
}

static OSStatus cycle_in(AudioObjectID device, const AudioTimeStamp * now, const AudioBufferList * in, const AudioTimeStamp * inTime, AudioBufferList * out,
                         const AudioTimeStamp * outTime, void * user) {
    (void)device;
    (void)now;
    (void)inTime;
    (void)out;
    (void)outTime;
    (void)user;
    const float * samples = in->mBuffers[0].mData;

    for (UInt32 i = 0; i < in->mBuffers[0].mDataByteSize / sizeof(float); i++) {
        atomic_fetch_add(&gIn.sound, (samples[i] == 0.25f) ? 1 : 0);
    }

    atomic_fetch_add(&gIn.count, (int)(in->mBuffers[0].mDataByteSize / sizeof(float)));
    return noErr;
}

static AudioObjectID installed(const char * uid) {
    AudioObjectPropertyAddress address = at(kAudioHardwarePropertyTranslateUIDToDevice, kAudioObjectPropertyScopeGlobal);
    CFStringRef                text    = CFStringCreateWithCString(NULL, uid, kCFStringEncodingUTF8);
    AudioObjectID              device  = 0;
    UInt32                     size    = sizeof(device);

    AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, sizeof(text), &text, &size, &device);
    CFRelease(text);
    return device;
}

static void test_installed(bool loop) {
    AudioObjectID             clock   = installed(GB_CLOCK_UID);
    AudioObjectID             back    = installed(GB_CLOCK_RETURN_UID);
    AudioDeviceIOProcID       play_id = NULL;
    AudioDeviceIOProcID       hear_id = NULL;

    printf("GenBridge Clock, as the Mac has it\n");
    check("both devices are in the Mac's device list", (clock != 0) && (back != 0));

    if ((clock == 0) || (back == 0)) {
        gAbsent = true;
        return;
    }
    bool                      started = (AudioDeviceCreateIOProcID(clock, cycle_out, NULL, &play_id) == noErr) && (AudioDeviceStart(clock, play_id) == noErr);

    if (loop) {
        started = started && (AudioDeviceCreateIOProcID(back, cycle_in, NULL, &hear_id) == noErr) && (AudioDeviceStart(back, hear_id) == noErr);
    }
    sleep(5);
    check("it runs", started && (atomic_load(&gOut.count) > 50));
    AudioDeviceStop(clock, play_id);
    AudioDeviceDestroyIOProcID(clock, play_id);

    if (loop) {
        AudioDeviceStop(back, hear_id);
        AudioDeviceDestroyIOProcID(back, hear_id);
    }
    // The time each block is for, against a straight line from the first to the last
    int                       count   = atomic_load(&gOut.count);
    int                       skip    = count / 5;
    double                    ticks   = (gOut.host[count - 1] - gOut.host[skip]) / (gOut.frame[count - 1] - gOut.frame[skip]);
    double                    worst   = 0.0;
    double                    early   = 1.0e12;
    double                    late    = -1.0e12;

    for (int i = skip; i < count; i++) {
        double lead = gOut.host[i] - gOut.woke[i];

        worst = fmax(worst, fabs((gOut.host[i] - gOut.host[skip]) - ((gOut.frame[i] - gOut.frame[skip]) * ticks)));
        early = fmin(early, lead);
        late  = fmax(late, lead);
    }

    mach_timebase_info_data_t base;

    mach_timebase_info(&base);

    double                    us      = (double)base.numer / (double)base.denom / 1000.0;

    printf("    %d blocks. Its clock: %.3f us from straight at most. The moment a program is called: %.0f us between earliest and latest\n",
           count, worst * us, (late - early) * us);
    check("its clock is steady to a microsecond", (worst * us) < 1.0);

    if (loop) {
        printf("    %ld of %d samples came back\n", atomic_load(&gIn.sound), atomic_load(&gIn.count));
        check("what is played comes back on its return", atomic_load(&gIn.sound) > (atomic_load(&gIn.count) * 9L / 10));
    }
}

int main(int argc, char ** argv) {
    setbuf(stdout, NULL);

    if (argc != 2) {
        printf("usage: clockTest <GenBridgeClock.driver> | --installed | --loop\n");
        return 2;
    }

    if ((strcmp(argv[1], "--installed") == 0) || (strcmp(argv[1], "--loop") == 0)) {
        test_installed(strcmp(argv[1], "--loop") == 0);
    } else {
        test_bundle(argv[1]);
    }
    printf("%s\n", (gFailed == 0) ? "ALL PASSED" : "CHECKS FAILED");
    return gAbsent ? 3 : ((gFailed == 0) ? 0 : 1);
}
