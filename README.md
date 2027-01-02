# GenBridge

[![GenBridge: all your audio devices, in your DAW. For Mac and Linux, with GenBridge Clock for the Mac](Docs/GenBridge-promo.png)](https://github.com/chrispurusha/GenBridge)

**Use more than one audio device in your DAW at once. Any of them, in or out, each on its own clock, with no aggregate device.**

Your DAW gives you one audio device. Your studio has several: the synth with its own USB output, the drum machine, the guitar processor, the interface on the desk, the speakers on the laptop.
GenBridge puts them in the same project:

- **Bring a device in.** Put GenBridge on a track, choose the device, and its audio is there, ready to record.
- **Play hardware like a plug-in.** GenBridge Instrument sends the notes, brings the synth's sound back, and measures how late it answers, so your DAW can line the recording up.
- **Send the mix out.** Put GenBridge last on the main track and it plays out of whichever device you like, at that device's own rate. Unplug it, and the next on your list takes over.
- **Keep them together.** No two devices run at quite the same speed, and that is what makes two at once click. GenBridge measures the difference all the time and cancels it.
- **Play through, with no DAW at all.** GenBridge Monitor, a small app, connects one device to another, with an Audio Unit such as an amp simulator in between.

<img src="Docs/images/play-out-panel.png" width="560" alt="GenBridge playing a mix out of the Mac's speakers, with its order of preference, Trim and level meter">

It is a VST3 and an Audio Unit for Mac, and a VST3 for Linux (experimental). It is free and open source. Donations are gratefully received: see [Support](#support).

> **Testers wanted.** GenBridge is a beta, and every studio is different. If you have a second device and a few minutes, please try it and
> [tell me how it went](https://github.com/chrispurusha/GenBridge/issues/new), working or not. What helps most is [here](#help-test-it).

**The easiest way to install it is with [ChrisPurushaInstaller](https://github.com/chrispurusha/ChrisPurushaInstaller)**, which also keeps it up to date and can remove it.
Or download it from the [releases page](https://github.com/chrispurusha/GenBridge/releases) and follow the "Read Me First.txt" inside:

| | |
|---|---|
| Mac | `.dmg`: macOS 12 or later, Apple silicon or Intel. VST3, Audio Unit, GenBridge Monitor and the optional GenBridge Clock |
| Linux | `-linux.tar.gz`: glibc 2.31 or later (Ubuntu 20.04, Debian 11), X11 or XWayland. Intel and ARM. VST3 |

## What it does

An aggregate device is macOS's answer to using two interfaces at once, and it is unreliable: devices fail to enumerate, and the clocks are not really reconciled. GenBridge is a plug-in that
opens the device itself, and hands its audio to the track it is on.

- **Two clocks, kept together.** No two devices run at exactly the same speed, so the buffer between them slowly fills or empties until it clicks. GenBridge measures the difference and resamples by
  a few parts per million, continuously, to cancel it.
- **GenBridge**, an effect, captures a device into a track. Any device the system offers will do, whatever its make.
- It also works the other way: last on the main track, it **plays the mix out** of a device of its own, at that device's rate and on its clock, whatever the DAW itself is set to.
- **GenBridge Instrument** also sends MIDI out, so a hardware synth can be played from a clip and recorded back. It measures how late the synth answers, for the host to compensate.
- **GenBridge Monitor**, an application, plays one device through another with no DAW.
- **GenBridge Clock**, optional and for the Mac, is a sound device with no hardware for a DAW to run from, so the DAW does not depend on any card: see [GenBridge Clock](Docs/playing-out.md#genbridge-clock-installing-and-removing-it).
- It remembers the settings of each device.

[How it works](Docs/how-it-works.md) has the measurements, and which devices really drift.

## Using it

1. Put **GenBridge** on an audio track, or **GenBridge Instrument** on a MIDI track.
2. Choose the **Device**. It opens nothing until you do.
3. Leave Rate and Buffer alone unless you need to: they belong to the device, and so to every other program using it.

The bottom of the panel shows how it is doing: **drift** is the difference between the two clocks, in parts per million, and **under** and **resync** should stay at 0.

- **To record it** in Ableton Live takes a second track: see [Recording in Live](Docs/live-recording-setup.md).
- **To export a song**, record the GenBridge track to audio first. A bounce faster than real time comes out silent, because the audio arrives from the hardware in real time.

### Measuring a synth's delay

On the Instrument, choose the synth's MIDI port and channel, and press **Measure**. It sends a note, waits for the sound, and sets the correction, which you can then nudge by hand.

- Use a sound with a fast attack that goes quiet quickly, with no reverb or delay. The same one every time makes the figures comparable.
- Check that the **Test Note** sounds on it.
- Each pair of audio device and MIDI port keeps its own figure.

### Playing out of another device

For a DAW set to one device or one sample rate, and speakers on another:

![GenBridge, last on the main track, plays the mix out of the sound card](Docs/images/play-out.svg)

1. Put **GenBridge** last on the main track, and set its **Role** to *Play out of a device*.
2. Choose the **Device**, and the **Output** pair. The mix comes from that device. It also goes on to the DAW's own output, so its meters move: if you can hear that too, switch **Pass on to host** to *Off*.
3. Set the level with **Trim**, beside the meter: the DAW's main volume comes after the plug-in.

Every device you choose is remembered in order of preference: GenBridge plays out of the first that is connected, and moves to the next when one is unplugged.

[Playing out of another device](Docs/playing-out.md) has the whole of it: the other way, which carries the metronome and the cue too, the optional GenBridge Clock, and what to do when something is wrong.

### Audio from the host

The synth can come in through your main interface instead, like Live's External Instrument but with the delay measured:

1. Put the **GenBridge Instrument** on a MIDI track and set **Source** to *Host input*. The Device,
   Rate, Buffer, Mode and Input rows grey out - there is no device being opened for them to describe.
2. Set the plug-in's own **MIDI Out** row to the synth's MIDI destination, and **Channel** to
   whatever it listens on. This is the plug-in sending MIDI itself, not Live's `MIDI To`.
3. Get the synth's audio into the plug-in. It needs an **audio track** whose input is the hardware
   input the synth is plugged into, monitoring **In** - a MIDI track's own routing cannot take a
   hardware input, which is why Live's External Instrument asks for one in its own panel rather than
   through a routing. From there, **either end can make the connection** and both are confirmed
   working on Live 12:

   - **Push** - set the audio track's `Audio To` to the GenBridge track's device. Nothing to
     configure on the plug-in at all; this is the simpler of the two.
   - **Pull** - leave the audio track's output alone and set the plug-in's own side-chain
     `Audio From` to that track, tapped **Pre FX** or **Post FX** so the tap survives muting it.
4. **Never point the side-chain at the plug-in's own track.** That is a feedback loop, Live mutes it,
   and the result is silence - the panel says `NO AUDIO from the host` in amber rather than leaving
   you to guess.
5. Press **Measure** with the synth able to sound and nothing else feeding the input,
   playing the kind of sound described above.

An External Instrument device in that path already compensates for itself: set its Hardware Latency to 0 while measuring.

### GenBridge Monitor

<img src="Docs/images/monitor-panel.png" width="420" alt="GenBridge Monitor's window, running between two devices">

A small application beside the plug-in. It routes one input pair (or one channel) of one
audio device to an output pair of another, as fast as two independent clocks allow - for example a guitar
processor's USB output into a mixer's USB return, to play and hear it while a DAW records something else
from the same device. It comes in the `.dmg`, for the Mac only.

A device's buffer size is one setting for the whole device, and the first app to open it sets it. The
monitor asks for its Buffer only when nothing else is using a device, otherwise it runs at the size in force
and says so; it restores a size it changed only if nobody else is using the device when it stops. For the
lowest delay in any start order, give the GenBridge plug-in the same Buffer for a device both use, and keep
the DAW's own buffer small when the output is the DAW's device. One instance runs at a time.

The Monitor can run one Audio Unit effect in the path, such as an amp simulator to play through with no DAW: click the Plug-in row to
choose any installed one. Edit Plug-in opens its window, and each plug-in's settings are remembered.

## State of it

A beta.

| | |
|---|---|
| Mac | Working, with real devices, in Ableton Live. Playing out of a device and GenBridge Clock are new, and have had little use yet |
| Linux | Opens in REAPER on ARM, and has recorded from a USB interface. Bridging a device into a track has not been checked there, and the Intel and AMD version has not been run yet |

### Help test it

A report helps, that something works as much as that it does not. Please [open an issue](https://github.com/chrispurusha/GenBridge/issues/new) with your system, your DAW and the device. Most useful now:

- **Other DAWs** than Ableton Live: Logic, Cubase, Bitwig, Reaper, Studio One.
- **Playing out of a device** for a long session: do **under** and **resync**, at the bottom of the panel, stay at 0? What happens when you unplug it and plug it back in?
- **GenBridge Clock** on a Mac other than mine: does it install, and does your DAW run from it?
- **Linux**, above all on Intel and AMD.

## Building

See [Docs/build.md](Docs/build.md). It is built on a Mac, with [SynthLib](https://github.com/chrispurusha/SynthLib) checked out beside this folder, and the VST3 SDK for the VST3.

## Support

If this is useful to you, you can [buy me a coffee](https://www.buymeacoffee.com/chrispurusha).

## Licence

GPL v3 or later: [LICENSE](LICENSE). Others' work it uses: [THIRD_PARTY.md](THIRD_PARTY.md).

## Trademarks

VST is a trademark of Steinberg Media Technologies GmbH. Core Audio is a trademark of Apple Inc. Other names here are trademarks of their owners, who have nothing to do with this project.

## Working with LLMs

Development started as a solo project. As the project has evolved, I've recently incorporated LLM-assisted development into the workflow, using it as a tool for research, coding, debugging, and experimentation.
