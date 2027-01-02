/*
 * GenBridge - what each row and figure of the plug-in means, for its tooltips. Included by gbDraw.c only.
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

#ifndef GB_HELP_H
#define GB_HELP_H

#include "controlHelp.h"

// The guides the Help menu opens
#define GB_GUIDE_PLAYING_OUT    "https://github.com/chrispurusha/GenBridge/blob/main/Docs/playing-out.md"
#define GB_GUIDE_RECORDING      "https://github.com/chrispurusha/GenBridge/blob/main/Docs/live-recording-setup.md"

// *INDENT-OFF*
static const tSynthLibHelp kGbHelp[] = {
    {"ROW", "Source", "Audio device records a device of its own, beside the one the host plays through. Host input takes the audio the host sends in, and only adds the MIDI and the measured latency."},
    {"ROW", "Role", "Capture a device brings another device's input into this track. Play out of a device, last on the main track, sends the mix to that device at its own rate and clock, whatever the host itself is set to. Align a recording sits on the track being recorded, and has the GenBridge it records from report enough latency to land in time."},
    {"ROW", "Device", "The device to record from or to play out of. It runs on its own clock, and GenBridge keeps it in step with the host. One that is unplugged is waited for; playing out, the next in the order of preference takes over meanwhile."},
    {"ROW", "Pass on to host", "The sound also goes on to the host's own output, so its meters move. Leave it On when the host plays to GenBridge Clock, where nobody hears it. If the host plays to real speakers you hear everything twice: switch it Off. What is passed on is as it came, before Trim."},
    {"ROW", "Order of preference", "The devices you have played out of, most preferred first. Drag one up or down to move it. GenBridge uses the first that is connected. If it goes, the next takes over at once; when a more preferred one is back, it is taken as soon as the host stops playing. Choosing a Device puts it above every other connected one. Each keeps its own Rate, Buffer, Output and Trim. A project keeps its own order, and a new GenBridge starts with the last one used."},
    {"ROW", "Rate", "The rate the device runs at, out of those it has. It is shared with every program using the device; The sound is always resampled, as the device and the host run on separate clocks. At the same rate it is only by the few millionths that keep the two in step; at different rates it is converted from one to the other."},
    {"ROW", "Buffer", "How many samples the device hands over at a time. Smaller is less latency and more chance of dropouts. Shared means another program is using the device, and its size stands."},
    {"ROW", "Mode", "Mono takes one input of the device to both sides, Stereo a pair."},
    {"ROW", "Input", "Which of the device's inputs to record, numbered as on the device."},
    {"ROW", "Output", "Which of the device's outputs to play out of, numbered as on the device."},
    {"ROW", "Delay", "How much later the sound leaves the device than it would leave the host. The host is not told, as its own output is silent."},
    {"ROW", "MIDI Out", "Where the notes of this track go: the instrument that the recording comes back from. Measure needs it too."},
    {"ROW", "Channel", "The MIDI channel the notes go out on. Source leaves them as the host sends them."},
    {"ROW", "Align", "How late the recording lands on this track, and what is being done about it. Green is in time. It listens while the GenBridge track plays."},
    {"ROW", "Extra", "Latency to report on top of GenBridge's own, for a host whose recordings land late. Align, on the recording track, sets it by itself."},
    {"ROW", "Trim", "The level of what is brought in or played out, from silence to +12 dB. 0 dB leaves it as it came. Double-click for 0 dB. Playing out, it is the last volume before the device: the host's own main volume comes after GenBridge and has no effect."},
    {"ROW", "Level", "The sound after Trim, left and right, in dB below full scale. Bright is the average, dimmer above it the peak, and the line the highest of the last moments. Yellow is the last 6 dB. Red is over 0 dB, where it distorts."},
    {"ROW", "Peak", "The highest level since it was last clicked. It turns red if that was over 0 dB. Click to start again."},
    {"ROW", "Latency", "How long the instrument takes from the note to its sound, averaged over several notes. A spread of about 1 ms can be trusted; a wide one cannot: use a sound with a sharp attack and no reverb."},
    {"ROW", "In use", "The correction now applied to the recording. Plus pulls it earlier, minus pushes it later. Measure sets it, and it can be moved by ear."},
    {"BUTTON", "Measure", "Plays a few notes to the instrument and times how soon they are heard, then corrects the recording by that much."},
    {"BUTTON", "Up", "Prefer this device to the one above it. It takes effect at once, even while playing."},
    {"BUTTON", "Down", "Prefer the device below to this one. It takes effect at once, even while playing."},
    {"BUTTON", "Forget", "Take this device off the list. If it is the one in use, the next that is connected takes over at once, or the sound goes to the host's own device if there is none. It comes back when you choose it again."},
    {"BUTTON", "Re-align", "Listens again from the start, after something has changed."},
    {"BUTTON", "Test note", "The note that Measure plays. The outer arrows move it an octave, the inner ones a semitone."},
    {"BUTTON", "Correction", "The outer arrows move the recording by 1 ms, the inner ones by 0.1 ms."},
    {"BUTTON", "Extra latency", "The outer arrows move it by 10 ms, the inner ones by 1 ms."},
    {"FIGURE", "ring", "Samples kept in hand between the two clocks, and the only part of the latency that GenBridge chooses. It is as small as both buffers allow."},
    {"FIGURE", "device", "The device's own delay, in samples: its buffer, plus what its driver adds on top. A smaller Buffer lowers only the first part."},
    {"FIGURE", "filter", "The delay of converting between the two clocks, in samples. It is small and does not change."},
    {"FIGURE", "measured", "What Measure found: the instrument's own delay from note to sound. 0 until it has been measured."},
    {"FIGURE", "in use", "The correction, which is part of what is reported to the host. After a measurement it is the same as measured, unless it was moved by hand."},
    {"FIGURE", "reported", "All of the latency together, as told to the host, which moves the recording earlier by this much. If takes still land late, the host is not making up for it."},
    {"FIGURE", "fill", "Samples in hand now, and how many are aimed for. The two should stay close. \"rec\" shows when the aim is below what is safe for these buffers: expect dropouts."},
    {"FIGURE", "drift", "How much faster or slower the device's clock runs than the host's, in parts per million. Tens are normal between two devices and are corrected; what matters is that it stays steady."},
    {"FIGURE", "under", "Times the samples in hand ran out, each a gap in the sound. It should stay at 0. If it climbs, use a larger Buffer."},
    {"FIGURE", "resync", "Times the samples in hand were put back to the aim in one jump, each perhaps heard as a click. It should stay at 0 once playing."},
    {"FIGURE", "notes", "Notes that came from the host, and notes sent to the instrument. 0 on the left: the host sends none. Left but not right: look at MIDI Out."},
};
// *INDENT-ON*

#endif // GB_HELP_H
