/*
 * GenBridge Clock - a sound device with no hardware, for a DAW to run from. Its time is the Mac's own.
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

// Notes: Docs/code-notes/gbClock.c.md - "// notes §k" refers there.

#include <CoreAudio/AudioServerPlugIn.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "gbClock.h"

#ifndef GB_VERSION_STRING
#define GB_VERSION_STRING    "dev"
#endif

#define CHANNELS             (GB_CLOCK_CHANNELS)
#define RING                 (65536u)   // a power of two
#define PERIOD               (16384u)
#define RATES                (4)
#define WIDTHS               (2)
#define CHANGES              (RATES * WIDTHS)
#define WIDTH_KEY            CFSTR("channels")

enum {
    eClock = 2,         // the one a DAW plays to
    eReturn,            // what was played to it, to be listened to. notes §1
    eClockOut,          // their streams
    eReturnIn
};

static const double             kRates[RATES]   = {44100.0, 48000.0, 88200.0, 96000.0};
static const UInt32             kWidths[WIDTHS] = {GB_CLOCK_USUAL, CHANNELS};

static AudioServerPlugInHostRef gHost;
static pthread_mutex_t          gLock         = PTHREAD_MUTEX_INITIALIZER;
static double                   gRate         = 48000.0;            // what the clock runs at
static double                   gShown[2]     = {48000.0, 48000.0}; // what each device says: notes §3
static _Atomic UInt32           gWide[2]      = {GB_CLOCK_USUAL, GB_CLOCK_USUAL}; // channels of each, changed while it is stopped: notes §5
static UInt32                   gRunning[2];
static double                   gAnchor;                            // host time of gAnchorFrame
static UInt64                   gAnchorFrame;
static UInt64                   gSeed         = 1;
static double                   gTicksPerSecond;
static _Atomic UInt32           gRefs         = 1;
static float                    gRing[RING][CHANNELS];
static _Atomic UInt64           gStamp[RING];                  // the frame each place holds, plus one. notes §2

typedef union {
    UInt32                       u[16];
    Float64                      d;
    CFTypeRef                    cf;
    AudioValueRange              range[RATES];
    AudioStreamBasicDescription  format;
    AudioStreamRangedDescription ranged[CHANGES];
    struct {
        UInt32                  tag;
        UInt32                  flags;
        UInt32                  count;
        AudioChannelDescription channel[CHANNELS];
    } layout;
} tValue;

static bool is_device(AudioObjectID object) {
    return (object == eClock) || (object == eReturn);
}

static bool is_stream(AudioObjectID object) {
    return (object == eClockOut) || (object == eReturnIn);
}

static int device_index(AudioObjectID object) {
    return ((object == eReturn) || (object == eReturnIn)) ? 1 : 0;
}

static AudioStreamBasicDescription format_at(double rate, UInt32 channels) {
    return (AudioStreamBasicDescription){
        .mSampleRate       = rate, .mFormatID = kAudioFormatLinearPCM, .mFormatFlags = kAudioFormatFlagsNativeFloatPacked,
        .mBytesPerPacket   = (UInt32)sizeof(float) * channels, .mFramesPerPacket = 1, .mBytesPerFrame = (UInt32)sizeof(float) * channels,
        .mChannelsPerFrame = channels, .mBitsPerChannel = 32
    };
}

static bool put_number(tValue * value, UInt32 * size, UInt32 number) {
    value->u[0] = number;
    *size       = sizeof(UInt32);
    return true;
}

static bool put_text(tValue * value, UInt32 * size, CFStringRef text) {
    value->cf = text;       // constants: nothing to release, and a caller's release is balanced by get()'s retain
    *size     = sizeof(CFStringRef);
    return true;
}

static bool is_text(AudioObjectPropertySelector selector) {
    return (selector == kAudioObjectPropertyManufacturer) || (selector == kAudioPlugInPropertyResourceBundle) || (selector == kAudioObjectPropertyName)
           || (selector == kAudioObjectPropertyFirmwareVersion) || (selector == kAudioDevicePropertyDeviceUID) || (selector == kAudioDevicePropertyModelUID);
}

static bool plug_in_value(AudioObjectPropertySelector selector, tValue * value, UInt32 * size) {
    switch (selector) {
        case kAudioObjectPropertyBaseClass:             return put_number(value, size, kAudioObjectClassID);

        case kAudioObjectPropertyClass:                 return put_number(value, size, kAudioPlugInClassID);

        case kAudioObjectPropertyOwner:                 return put_number(value, size, kAudioObjectUnknown);

        case kAudioObjectPropertyManufacturer:          return put_text(value, size, CFSTR("ChrisPurusha"));

        case kAudioPlugInPropertyResourceBundle:        return put_text(value, size, CFSTR(""));

        case kAudioPlugInPropertyTranslateUIDToDevice:  return put_number(value, size, kAudioObjectUnknown);

        case kAudioObjectPropertyOwnedObjects:
        case kAudioPlugInPropertyDeviceList:
            value->u[0] = eClock;
            value->u[1] = eReturn;
            *size       = 2 * sizeof(UInt32);
            return true;

        default:
            return false;
    }
}

static bool device_value(AudioObjectID object, const AudioObjectPropertyAddress * address, tValue * value, UInt32 * size) {
    bool                     listens = (object == eReturn);
    AudioObjectPropertyScope own     = listens ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput;

    switch (address->mSelector) {
        case kAudioObjectPropertyBaseClass:             return put_number(value, size, kAudioObjectClassID);

        case kAudioObjectPropertyClass:                 return put_number(value, size, kAudioDeviceClassID);

        case kAudioObjectPropertyOwner:                 return put_number(value, size, kAudioObjectPlugInObject);

        case kAudioObjectPropertyName:                  return put_text(value, size, listens ? CFSTR(GB_CLOCK_RETURN_NAME) : CFSTR(GB_CLOCK_NAME));

        case kAudioObjectPropertyManufacturer:          return put_text(value, size, CFSTR("ChrisPurusha"));

        case kAudioDevicePropertyDeviceUID:             return put_text(value, size, listens ? CFSTR(GB_CLOCK_RETURN_UID) : CFSTR(GB_CLOCK_UID));

        case kAudioDevicePropertyModelUID:              return put_text(value, size, CFSTR("GenBridgeClock_Model"));

        case kAudioObjectPropertyFirmwareVersion:       return put_text(value, size, CFSTR(GB_VERSION_STRING));

        case kAudioDevicePropertyTransportType:         return put_number(value, size, kAudioDeviceTransportTypeVirtual);

        case kAudioDevicePropertyClockDomain:           return put_number(value, size, 0);

        case kAudioDevicePropertyDeviceIsAlive:         return put_number(value, size, 1);

        case kAudioDevicePropertyDeviceIsRunning:       return put_number(value, size, gRunning[device_index(object)] > 0);

        // Never taken for the Mac's own sound: it would go nowhere
        case kAudioDevicePropertyDeviceCanBeDefaultDevice:
        case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice:
        case kAudioDevicePropertyLatency:
        case kAudioDevicePropertySafetyOffset:
        case kAudioDevicePropertyIsHidden:
            return put_number(value, size, 0);

        case kAudioDevicePropertyZeroTimeStampPeriod:   return put_number(value, size, PERIOD);

        case kAudioDevicePropertyClockAlgorithm:        return put_number(value, size, kAudioDeviceClockAlgorithmRaw);

        case kAudioDevicePropertyClockIsStable:         return put_number(value, size, 1);

        case kAudioObjectPropertyOwnedObjects:
        case kAudioDevicePropertyStreams:

            if ((address->mScope != kAudioObjectPropertyScopeGlobal) && (address->mScope != own)) {
                *size = 0;
                return true;
            }
            return put_number(value, size, listens ? eReturnIn : eClockOut);

        case kAudioObjectPropertyControlList:
            *size               = 0;
            return true;

        case kAudioDevicePropertyRelatedDevices:
            return put_number(value, size, object);

        case kAudioDevicePropertyPreferredChannelsForStereo:
            value->u[0]         = 1;
            value->u[1]         = 2;
            *size               = 2 * sizeof(UInt32);
            return true;

        case kAudioDevicePropertyPreferredChannelLayout:
            memset(&value->layout, 0, sizeof(value->layout));
            value->layout.count = gWide[device_index(object)];

            for (UInt32 c = 0; c < value->layout.count; c++) {
                value->layout.channel[c].mChannelLabel = kAudioChannelLabel_Discrete_0 + c;
            }

            *size               = (UInt32)(offsetof(tValue, layout.channel) + (sizeof(AudioChannelDescription) * value->layout.count));
            return true;

        case kAudioDevicePropertyNominalSampleRate:
            value->d            = gShown[device_index(object)];
            *size               = sizeof(Float64);
            return true;

        case kAudioDevicePropertyAvailableNominalSampleRates:

            if (listens) {          // notes §3 - it follows; asking it for a rate must not move the DAW
                value->range[0] = (AudioValueRange){
                    gShown[1], gShown[1]
                };
                *size           = sizeof(AudioValueRange);
                return true;
            }

            for (int i = 0; i < RATES; i++) {
                value->range[i] = (AudioValueRange){
                    kRates[i], kRates[i]
                };
            }

            *size               = sizeof(value->range);
            return true;

        default:
            return false;
    }
}

static bool stream_value(AudioObjectID object, AudioObjectPropertySelector selector, tValue * value, UInt32 * size) {
    bool listens = (object == eReturnIn);

    switch (selector) {
        case kAudioObjectPropertyBaseClass:         return put_number(value, size, kAudioObjectClassID);

        case kAudioObjectPropertyClass:             return put_number(value, size, kAudioStreamClassID);

        case kAudioObjectPropertyOwner:             return put_number(value, size, listens ? eReturn : eClock);

        case kAudioStreamPropertyIsActive:          return put_number(value, size, 1);

        case kAudioStreamPropertyDirection:         return put_number(value, size, listens ? 1 : 0);

        case kAudioStreamPropertyTerminalType:      return put_number(value, size, kAudioStreamTerminalTypeLine);

        case kAudioStreamPropertyStartingChannel:   return put_number(value, size, 1);

        case kAudioStreamPropertyLatency:           return put_number(value, size, 0);

        case kAudioObjectPropertyOwnedObjects:
            *size         = 0;
            return true;

        case kAudioStreamPropertyVirtualFormat:
        case kAudioStreamPropertyPhysicalFormat:
            value->format = format_at(gShown[device_index(object)], gWide[device_index(object)]);
            *size         = sizeof(value->format);
            return true;

        case kAudioStreamPropertyAvailableVirtualFormats:
        case kAudioStreamPropertyAvailablePhysicalFormats:
        {
            int count = listens ? 1 : CHANGES;

            for (int i = 0; i < count; i++) {
                double rate = listens ? gShown[1] : kRates[i % RATES];

                value->ranged[i].mFormat          = format_at(rate, listens ? gWide[1] : kWidths[i / RATES]);
                value->ranged[i].mSampleRateRange = (AudioValueRange){
                    rate, rate
                };
            }

            *size = (UInt32)(sizeof(AudioStreamRangedDescription) * (size_t)count);
            return true;
        }

        default:
            return false;
    }
}

// False when the object has no such property
static bool read_value(AudioObjectID object, const AudioObjectPropertyAddress * address, tValue * value, UInt32 * size) {
    bool found = false;

    pthread_mutex_lock(&gLock);

    if (object == kAudioObjectPlugInObject) {
        found = plug_in_value(address->mSelector, value, size);
    } else if (is_device(object)) {
        found = device_value(object, address, value, size);
    } else if (is_stream(object)) {
        found = stream_value(object, address->mSelector, value, size);
    }
    pthread_mutex_unlock(&gLock);

    return found;
}

static bool can_set(AudioObjectID object, AudioObjectPropertySelector selector) {
    return ((object == eClock) && (selector == kAudioDevicePropertyNominalSampleRate))
           || ((object == eClockOut) && ((selector == kAudioStreamPropertyVirtualFormat) || (selector == kAudioStreamPropertyPhysicalFormat)));
}

static double ticks_per_period(void) {
    return ((double)PERIOD * gTicksPerSecond) / gRate;
}

// gLock held. The newest whole period that has begun
static void bring_anchor_up(double now) {
    double step    = ticks_per_period();
    double periods = (now > gAnchor) ? (double)(UInt64)((now - gAnchor) / step) : 0.0;

    gAnchor      += periods * step;
    gAnchorFrame += (UInt64)periods * PERIOD;
}

static HRESULT query_interface(void * self, REFIID id, LPVOID * out);

static ULONG add_ref(void * self) {
    (void)self;
    return atomic_fetch_add(&gRefs, 1) + 1;
}

static ULONG release_ref(void * self) {
    (void)self;
    return atomic_fetch_sub(&gRefs, 1) - 1;
}

static OSStatus initialize(AudioServerPlugInDriverRef driver, AudioServerPlugInHostRef host) {
    (void)driver;
    mach_timebase_info_data_t base;

    mach_timebase_info(&base);
    gTicksPerSecond = (1.0e9 * (double)base.denom) / (double)base.numer;
    gHost           = host;

    CFPropertyListRef         kept     = NULL;      // notes §5
    SInt32                    channels = 0;

    if ((host->CopyFromStorage(host, WIDTH_KEY, &kept) == noErr) && (kept != NULL)) {
        if ((CFGetTypeID(kept) == CFNumberGetTypeID()) && CFNumberGetValue(kept, kCFNumberSInt32Type, &channels) && (channels == CHANNELS)) {
            gWide[0] = CHANNELS;
            gWide[1] = CHANNELS;
        }
        CFRelease(kept);
    }
    return noErr;
}

static OSStatus create_device(AudioServerPlugInDriverRef driver, CFDictionaryRef description, const AudioServerPlugInClientInfo * client, AudioObjectID * out) {
    (void)driver;
    (void)description;
    (void)client;
    (void)out;
    return kAudioHardwareUnsupportedOperationError;
}

static OSStatus destroy_device(AudioServerPlugInDriverRef driver, AudioObjectID object) {
    (void)driver;
    (void)object;
    return kAudioHardwareUnsupportedOperationError;
}

static OSStatus client_changed(AudioServerPlugInDriverRef driver, AudioObjectID object, const AudioServerPlugInClientInfo * client) {
    (void)driver;
    (void)client;
    return is_device(object) ? noErr : kAudioHardwareBadObjectError;
}

static void keep_width(UInt32 channels) {
    SInt32      number = (SInt32)channels;
    CFNumberRef value  = CFNumberCreate(NULL, kCFNumberSInt32Type, &number);

    gHost->WriteToStorage(gHost, WIDTH_KEY, value);
    CFRelease(value);
}

// notes §3 - the host has stopped this device for it. The first of the two moves the clock
static OSStatus perform_change(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt64 action, void * info) {
    (void)driver;
    (void)info;

    if (!is_device(object) || (action >= CHANGES)) {
        return kAudioHardwareBadObjectError;
    }
    const double rate     = kRates[action % RATES];
    const UInt32 channels = kWidths[action / RATES];

    pthread_mutex_lock(&gLock);

    if (gRate != rate) {
        double now = (double)mach_absolute_time();

        bring_anchor_up(now);
        gAnchorFrame += PERIOD;         // on a fresh period from now, past anything written
        gAnchor       = now;
        gRate         = rate;
        gSeed++;
    }
    bool widened = gWide[device_index(object)] != channels;

    gShown[device_index(object)] = rate;
    gWide[device_index(object)]  = channels;
    pthread_mutex_unlock(&gLock);

    if (widened && (object == eClock)) {
        keep_width(channels);
    }

    return noErr;
}

static OSStatus abort_change(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt64 action, void * info) {
    (void)driver;
    (void)object;
    (void)action;
    (void)info;
    return noErr;
}

static Boolean has_property(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client, const AudioObjectPropertyAddress * address) {
    (void)driver;
    (void)client;
    tValue value;
    UInt32 size = 0;

    return read_value(object, address, &value, &size);
}

static OSStatus is_settable(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client, const AudioObjectPropertyAddress * address, Boolean * out) {
    if (!has_property(driver, object, client, address)) {
        return kAudioHardwareUnknownPropertyError;
    }
    *out = can_set(object, address->mSelector);
    return noErr;
}

static OSStatus property_size(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client, const AudioObjectPropertyAddress * address,
                              UInt32 qualifierSize, const void * qualifier, UInt32 * out) {
    (void)driver;
    (void)client;
    (void)qualifierSize;
    (void)qualifier;
    tValue value;

    return read_value(object, address, &value, out) ? noErr : kAudioHardwareUnknownPropertyError;
}

static OSStatus get_property(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client, const AudioObjectPropertyAddress * address,
                             UInt32 qualifierSize, const void * qualifier, UInt32 room, UInt32 * used, void * out) {
    (void)driver;
    (void)client;
    tValue value;
    UInt32 size = 0;

    if (!read_value(object, address, &value, &size)) {
        return kAudioHardwareUnknownPropertyError;
    }

    if (is_text(address->mSelector)) {
        if (room < size) {
            return kAudioHardwareBadPropertySizeError;
        }
        CFRetain(value.cf);
    } else if (address->mSelector == kAudioPlugInPropertyTranslateUIDToDevice) {
        if ((qualifierSize != sizeof(CFStringRef)) || (qualifier == NULL)) {
            return kAudioHardwareBadPropertySizeError;
        }
        CFStringRef wanted = *(const CFStringRef *)qualifier;

        value.u[0] = CFEqual(wanted, CFSTR(GB_CLOCK_UID)) ? eClock : (CFEqual(wanted, CFSTR(GB_CLOCK_RETURN_UID)) ? eReturn : kAudioObjectUnknown);
    }
    *used = (size < room) ? size : room;        // a list may be asked for in part
    memcpy(out, &value, *used);
    return noErr;
}

static OSStatus set_property(AudioServerPlugInDriverRef driver, AudioObjectID object, pid_t client, const AudioObjectPropertyAddress * address,
                             UInt32 qualifierSize, const void * qualifier, UInt32 size, const void * in) {
    (void)qualifierSize;
    (void)qualifier;
    double rate     = 0.0;
    double current  = 0.0;
    UInt32 channels = gWide[0];

    if (!has_property(driver, object, client, address)) {
        return kAudioHardwareUnknownPropertyError;
    }

    if (!can_set(object, address->mSelector)) {
        return kAudioHardwareIllegalOperationError;
    }

    if (size < ((object == eClock) ? sizeof(Float64) : sizeof(AudioStreamBasicDescription))) {
        return kAudioHardwareBadPropertySizeError;
    }

    if (object == eClock) {
        rate = *(const Float64 *)in;
    } else {
        AudioStreamBasicDescription wanted = *(const AudioStreamBasicDescription *)in;
        AudioStreamBasicDescription ours   = format_at(wanted.mSampleRate, wanted.mChannelsPerFrame);

        if ((wanted.mFormatID != ours.mFormatID) || (wanted.mBytesPerFrame != ours.mBytesPerFrame) || (wanted.mBitsPerChannel != ours.mBitsPerChannel)) {
            return kAudioDeviceUnsupportedFormatError;
        }
        rate     = wanted.mSampleRate;
        channels = wanted.mChannelsPerFrame;
    }
    pthread_mutex_lock(&gLock);
    current = gShown[0];
    pthread_mutex_unlock(&gLock);

    if ((rate == current) && (channels == gWide[0])) {
        return noErr;
    }

    for (UInt64 i = 0; i < CHANGES; i++) {
        if ((kRates[i % RATES] == rate) && (kWidths[i / RATES] == channels)) {
            OSStatus status = gHost->RequestDeviceConfigurationChange(gHost, eClock, i, NULL);

            return (status != noErr) ? status : gHost->RequestDeviceConfigurationChange(gHost, eReturn, i, NULL);
        }
    }

    return kAudioDeviceUnsupportedFormatError;
}

static OSStatus start_io(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client) {
    (void)driver;
    (void)client;

    if (!is_device(object)) {
        return kAudioHardwareBadObjectError;
    }
    pthread_mutex_lock(&gLock);

    if ((gRunning[0] + gRunning[1]) == 0) {     // one clock for both: the second joins it
        gAnchorFrame += 2 * (UInt64)RING;       // no frame number is used twice, so nothing old is ever heard
        gAnchorFrame -= gAnchorFrame % PERIOD;
        gAnchor       = (double)mach_absolute_time();
        gSeed++;
    }
    gRunning[device_index(object)]++;
    pthread_mutex_unlock(&gLock);

    return noErr;
}

static OSStatus stop_io(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client) {
    (void)driver;
    (void)client;

    if (!is_device(object)) {
        return kAudioHardwareBadObjectError;
    }
    pthread_mutex_lock(&gLock);

    if (gRunning[device_index(object)] > 0) {
        gRunning[device_index(object)]--;
    }
    pthread_mutex_unlock(&gLock);

    return noErr;
}

static OSStatus zero_time_stamp(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client, Float64 * frame, UInt64 * host, UInt64 * seed) {
    (void)driver;
    (void)client;

    if (!is_device(object)) {
        return kAudioHardwareBadObjectError;
    }
    pthread_mutex_lock(&gLock);
    bring_anchor_up((double)mach_absolute_time());
    *frame = (Float64)gAnchorFrame;
    *host  = (UInt64)gAnchor;
    *seed  = gSeed;
    pthread_mutex_unlock(&gLock);

    return noErr;
}

static OSStatus will_do(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client, UInt32 operation, Boolean * will, Boolean * inPlace) {
    (void)driver;
    (void)client;
    *will    = ((object == eReturn) && (operation == kAudioServerPlugInIOOperationReadInput))
               || ((object == eClock) && (operation == kAudioServerPlugInIOOperationWriteMix));
    *inPlace = true;
    return noErr;
}

static OSStatus operation_edge(AudioServerPlugInDriverRef driver, AudioObjectID object, UInt32 client, UInt32 operation, UInt32 frames,
                               const AudioServerPlugInIOCycleInfo * cycle) {
    (void)driver;
    (void)object;
    (void)client;
    (void)operation;
    (void)frames;
    (void)cycle;
    return noErr;
}

// notes §2
static OSStatus do_operation(AudioServerPlugInDriverRef driver, AudioObjectID object, AudioObjectID stream, UInt32 client, UInt32 operation, UInt32 frames,
                             const AudioServerPlugInIOCycleInfo * cycle, void * main, void * second) {
    (void)driver;
    (void)object;
    (void)stream;
    (void)client;
    (void)second;
    float *      samples = main;
    const UInt32 width   = gWide[device_index(object)];
    const size_t bytes   = sizeof(float) * width;

    if (operation == kAudioServerPlugInIOOperationWriteMix) {
        UInt64 at = (UInt64)cycle->mOutputTime.mSampleTime;

        for (UInt32 i = 0; i < frames; i++) {
            UInt32 place = (UInt32)((at + i) & (RING - 1u));

            atomic_store_explicit(&gStamp[place], 0, memory_order_relaxed);
            atomic_thread_fence(memory_order_release);
            memcpy(gRing[place], &samples[i * width], bytes);
            memset(&gRing[place][width], 0, sizeof(gRing[place]) - bytes);
            atomic_store_explicit(&gStamp[place], at + i + 1, memory_order_release);
        }
    } else if (operation == kAudioServerPlugInIOOperationReadInput) {
        UInt64 at = (UInt64)cycle->mInputTime.mSampleTime;

        for (UInt32 i = 0; i < frames; i++) {
            UInt32 place = (UInt32)((at + i) & (RING - 1u));

            if (atomic_load_explicit(&gStamp[place], memory_order_acquire) == (at + i + 1)) {
                memcpy(&samples[i * width], gRing[place], bytes);
            } else {
                memset(&samples[i * width], 0, bytes);
            }
        }
    }
    return noErr;
}

static AudioServerPlugInDriverInterface   gInterface = {
    .QueryInterface                   = query_interface,
    .AddRef                           = add_ref,
    .Release                          = release_ref,
    .Initialize                       = initialize,
    .CreateDevice                     = create_device,
    .DestroyDevice                    = destroy_device,
    .AddDeviceClient                  = client_changed,
    .RemoveDeviceClient               = client_changed,
    .PerformDeviceConfigurationChange = perform_change,
    .AbortDeviceConfigurationChange   = abort_change,
    .HasProperty                      = has_property,
    .IsPropertySettable               = is_settable,
    .GetPropertyDataSize              = property_size,
    .GetPropertyData                  = get_property,
    .SetPropertyData                  = set_property,
    .StartIO                          = start_io,
    .StopIO                           = stop_io,
    .GetZeroTimeStamp                 = zero_time_stamp,
    .WillDoIOOperation                = will_do,
    .BeginIOOperation                 = operation_edge,
    .DoIOOperation                    = do_operation,
    .EndIOOperation                   = operation_edge
};
static AudioServerPlugInDriverInterface * gDriver = &gInterface;

static HRESULT query_interface(void * self, REFIID id, LPVOID * out) {
    CFUUIDRef wanted = CFUUIDCreateFromUUIDBytes(NULL, id);
    bool      ours   = CFEqual(wanted, IUnknownUUID) || CFEqual(wanted, kAudioServerPlugInDriverInterfaceUUID);

    CFRelease(wanted);
    *out = ours ? &gDriver : NULL;

    if (ours) {
        add_ref(self);
    }
    return ours ? S_OK : E_NOINTERFACE;
}

// Named in the bundle's Info.plist (do-clock)
__attribute__((visibility("default"))) void * GenBridgeClockFactory(CFAllocatorRef allocator, CFUUIDRef type);

void * GenBridgeClockFactory(CFAllocatorRef allocator, CFUUIDRef type) {
    (void)allocator;
    return CFEqual(type, kAudioServerPlugInTypeUUID) ? &gDriver : NULL;
}
