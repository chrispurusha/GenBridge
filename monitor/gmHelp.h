/*
 * GenBridge Monitor - what each row and figure means, for its tooltips. Included by gmDraw.c only.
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

#ifndef GM_HELP_H
#define GM_HELP_H

#include "controlHelp.h"

// *INDENT-OFF*
static const tSynthLibHelp kGmHelp[] = {
    {"INPUT", "Input", "The device to listen to. Only what it puts on the channels below is heard. GenBridge Clock Return is what a DAW plays to GenBridge Clock."},
    {"INPUT", "Channels", "Which of the input's channels to take, numbered as on the device."},
    {"INPUT", "Format", "Mono takes one channel and sends it to both sides, Stereo takes a pair."},
    {"INPUT", "Rate", "The rate to run the input at. Left as the device is, it works too: the two ends need not match."},
    {"OUTPUT", "Output", "The device to play it through."},
    {"OUTPUT", "Channels", "Which of the output's channels to play on."},
    {"OUTPUT", "Format", "Stereo plays a pair. Mono adds both sides into one channel."},
    {"OUTPUT", "Buffer", "How many samples each device hands over at a time. Smaller is less delay and more chance of dropouts. A device in use elsewhere keeps the size it has."},
    {"OUTPUT", "Safety", "Extra sound kept in hand against dropouts, and that much more delay. At 0 it holds only what the buffers need."},
    {"OUTPUT", "Plug-in", "An Audio Unit effect in the path, such as an amplifier to play through. Its own delay is added to the latency."},
    {"ROW", "Input trim", "The level going in, before the plug-in. An amplifier plug-in is driven harder with more."},
    {"ROW", "Output trim", "The level going out. 0 dB leaves it as it is. Double-click for 0 dB."},
    {"ROW", "In", "What comes in after Input trim, left above right, from -60 dB. Red is at the top, where it distorts."},
    {"ROW", "Out", "What goes out after Output trim, left above right, from -60 dB. Red is at the top, where it distorts."},
    {"BUTTON", "Start and Stop", "Starts or stops the sound. It stays as you leave it, and starts again by itself next time."},
    {"BUTTON", "Edit Plug-in", "Opens the plug-in's own window."},
    {"BUTTON", "Display", "Stops drawing the meters and figures, to save the computer some work. The sound carries on."},
    {"FIGURE", "latency", "The whole delay from input to output: what the devices need, and what the bridge between them adds. It is worked out from what the drivers report, so the true figure may be a little higher. Under about 10 ms feels immediate."},
    {"FIGURE", "buffers", "The buffers the two devices are really running at, in samples. They differ from Buffer where another program holds the device."},
    {"FIGURE", "fill", "Samples in hand between the two clocks now, and how many are aimed for. The two should stay close."},
    {"FIGURE", "dropouts", "Times the sound ran out, and times it had to jump back in step. Both should stay at 0. If they climb, raise Safety or Buffer."},
    {"FIGURE", "drift", "How far apart the two devices' clocks run, in parts per million. It is corrected all the time: tens are normal, and steady is what matters."},
    {"FIGURE", "rates", "The rates the input and the output are running at. They may differ."},
};
// *INDENT-ON*

#endif // GM_HELP_H
