# Playing out of another device

A DAW runs on one audio device: that device's clock, its sample rate, its inputs and outputs. This is how to let it run on one and be heard through another: a card at a different rate, or one you want to be
able to unplug.

- [Which way to do it](#which-way-to-do-it)
- [With GenBridge on the main track](#with-genbridge-on-the-main-track)
- [With GenBridge Clock and GenBridge Monitor](#with-genbridge-clock-and-genbridge-monitor)
- [GenBridge Clock: installing and removing it](#genbridge-clock-installing-and-removing-it)
- [When something is wrong](#when-something-is-wrong)
- [Questions](#questions)

The steps name Ableton Live; other DAWs differ only in where the settings are.

## Which way to do it

| | GenBridge on the main track | GenBridge Clock and GenBridge Monitor |
|---|---|---|
| Needs | The plug-in only | GenBridge Clock installed, and GenBridge Monitor left running |
| Works on | Mac (and Linux, not tried yet) | Mac |
| Delay | The least, about 12 to 15 ms with small buffers | More: the DAW's buffer comes on top |
| Metronome, previews, cue | Not heard on the card | Heard |
| Main volume | After the plug-in, so use the plug-in's **Trim** | Works as usual |
| Other programs | No | Yes, any that lets you choose its output |

Start with the first. It needs nothing installed beyond the plug-in. Use one way or the other, not both at once, or you hear everything twice.

## With GenBridge on the main track

![GenBridge, last on the main track, plays the mix out of the sound card. Live's own audio device is silent and only keeps time](images/play-out.svg)

1. In Live's audio settings, choose a device that is always there, such as the Mac's own speakers, and the sample rate to work at. It only keeps time now. [GenBridge Clock](#genbridge-clock-installing-and-removing-it)
   does this too.
2. Put **GenBridge** on the **Main** track, after everything else.
3. Set **Role** to *Play out of a device*.
4. Choose the **Device**, and the **Output** pair. The line under the name turns green, and the sound comes from that device.
5. Set the level with **Trim**.
6. If Live's own output is something you can hear, switch **Pass on to host** to *Off*, or you hear everything twice. On GenBridge Clock leave it *On*: nobody hears it, and Live's main meter moves.

<img src="images/play-out-panel.png" width="666" alt="GenBridge's panel, playing a track out of the Mac's speakers, with Trim and the level meter upright at the right">

What to look at:

- **Delay** is how much later the sound leaves the card than it reaches GenBridge. A smaller **Buffer** makes it shorter.
- **Rate** lists the rates the device has, and says how the sound is resampled. With Live at another rate it is converted from that. At the same rate it is still resampled, by a few millionths, as the two run on separate clocks.
- **Level**, at the right, is the sound after Trim: bright the average, dim the peak, and above it the highest since you last clicked that figure. Keep it below 0.
- **under** and **resync** should stay at 0. If they climb, choose a larger Buffer.
- **drift** is how far apart the two clocks run. Tens are normal, and are corrected.

Hardware inputs come in the same way, the other way round: a **GenBridge** on an audio track with the Role *Capture a device*. See [Recording in Live](live-recording-setup.md).

**Exporting** works as always: the file gets the mix, and the card is silent meanwhile. **If the device is missing or unplugged**, the next one in the order of preference takes over, and if there is none, the mix goes to Live's own device until one is back.

### More than one device

<img src="images/play-out-order.png" width="470" alt="The order of preference at the bottom of the panel: RME Fireface UCX, not connected; MacBook Pro Speakers, in use; Studio Dock, not connected. Each has its buttons Up, Down and Forget">

Every **Device** you choose is remembered at the bottom of the panel, and GenBridge plays out of the first that is connected. So with a card in the studio and headphones on the move, the same project finds its way.

- Choosing a Device puts it above every other connected one. Drag one up or down to change the order, or use **Up** and **Down**. It takes effect when you let go, even while playing.
- When the one in use is unplugged, the next takes over within a second.
- When a more preferred one is back, it is taken as soon as you stop Live, so the sound is never moved while you play.
- Only devices you have chosen are in the list: one you never chose is never used. Up to eight are kept.
- Each keeps its own Rate, Buffer, Output and Trim. **Forget** takes one off the list. If it is the one in use, the next that is connected takes over at once; if there is none, the mix goes to Live's own device.
- A project keeps its own order. A new GenBridge starts with the last one used.
- To play out of nothing, choose *None*.

## With GenBridge Clock and GenBridge Monitor

![Live plays to GenBridge Clock. GenBridge Monitor takes the sound from GenBridge Clock Return and plays it out of the sound card](images/clock-monitor.svg)

1. [Install GenBridge Clock](#genbridge-clock-installing-and-removing-it).
2. In Live's audio settings choose **GenBridge Clock** as the output, **no device** as the input, and the sample rate to work at.
3. Open **GenBridge Monitor**. Set **Input** to *GenBridge Clock Return*, channels 1 - 2, and **Output** to your sound card.
4. Press **Start**. It starts by itself next time.

GenBridge Monitor shows the delay and any dropouts at the bottom. Here it is between two other devices:

<img src="images/monitor-panel.png" width="520" alt="GenBridge Monitor's window, running between two devices, with its latency, buffers, dropouts and drift">

It carries one stereo pair to one device. If you change Live's sample rate, it follows by itself within a few seconds.

## GenBridge Clock: installing and removing it

GenBridge Clock is an optional sound device with no hardware behind it. It makes no sound itself: it keeps time for the DAW, by the Mac's own timer, so the DAW does not depend on any card. It is for the Mac only,
and new.

**Save your work first: all sound on the Mac stops for a few seconds,** and your DAW may need its audio device chosen again afterwards.

Open the GenBridge plug-in, click **Help** at its top left and choose **Install GenBridge Clock...** It says what will happen and asks before it does anything, then macOS asks for
your password, as the folder the clock goes in belongs to the system. GenBridge never sees the password. At the end it says whether the clock is installed; if macOS did not load it,
it is taken out again.

Once it is installed, the same menu has **Update GenBridge Clock...**, which puts in the one that came with this GenBridge, and **Remove GenBridge Clock...** If your DAW runs from
the clock, choose another audio device in it before removing it.

If your DAW does not allow a plug-in to do this, quit it and use Terminal instead: the line is under *TO INSTALL IT* in the `Read Me First.txt` of the downloaded `.dmg`. It looks
like this, with the version you have, and `remove` in place of `install` takes it out:

```
zsh "/Volumes/GenBridge 0.1.1-beta.5/GenBridge Clock/setup" install
```

From a copy of this repository it is `./do-clock install`.

It appears as two devices, in any program's list:

| | |
|---|---|
| **GenBridge Clock** | The one to play to. One stereo pair, at 44.1, 48, 88.2 or 96 kHz. For 8 outputs, choose the 8-channel format in Audio MIDI Setup |
| **GenBridge Clock Return** | What was played to it, to be listened to. One stereo pair, or 8 inputs by the same choice, always at the clock's rate |

They are apart so that a DAW never finds its own output among its inputs, where a monitored track would howl. Neither is ever taken for the Mac's own sound.

## When something is wrong

| What you see or hear | What to do |
|---|---|
| Nothing from the card, and GenBridge says *choose a Device* | Choose the **Device**. Until then the DAW plays the track itself |
| *none of the devices below is connected* | They are unplugged or switched off. It starts by itself when one is back |
| It plays out of the wrong device | The first connected one in the order of preference is used. Move yours **Up** |
| *bypassed* | Switch the plug-in on in the DAW |
| Everything twice, slightly apart | The DAW's own output can be heard too: switch **Pass on to host** to *Off*. Or two ways at once: use GenBridge on the main track, or GenBridge Monitor, not both |
| The DAW's main meter does not move | Switch **Pass on to host** to *On* |
| The DAW's main volume does nothing | It comes after the plug-in. Use GenBridge's **Trim** |
| No metronome | It does not pass the main track. Use GenBridge Clock and GenBridge Monitor for that |
| Clicks, and **under** or **resync** climbing | A larger **Buffer**, in GenBridge or the DAW. In GenBridge Monitor, more **Safety** |
| GenBridge Monitor runs, its **In** meter does not move | Is the DAW's output *GenBridge Clock*? Is GenBridge Monitor allowed in System Settings > Privacy & Security > Microphone? macOS asks for that for any input, this one too |
| *choose your sound card as the output, not GenBridge Clock* | GenBridge Monitor would have played the sound back to where it came from |
| The speed or pitch is wrong after the card's rate was changed elsewhere | It is opened again within a few seconds. If not, choose the Device again and [say so](https://github.com/chrispurusha/GenBridge/issues/new) |

Every row and figure explains itself when you rest the mouse on it; press **?** to turn that on or off. This guide opens from the **Help** menu.

## Questions

**Does a clock without hardware jitter?** Not in the sound. GenBridge Clock counts from the Mac's timer, in a straight line. What varies is the moment the DAW is called to fill a buffer, as it does with any card,
and the buffer covers it. Installing it ends with a measurement of both on your Mac.

**Does the resampling harm the sound?** Its error is about 100 dB below the signal. The speed is corrected by some parts in a million, far less than anyone can hear. [How it works](how-it-works.md) has the measurements.

**Can two GenBridges play to one card, on different outputs?** Yes, but each keeps its own time, so they are not together to the sample.

**Is MIDI clock any steadier?** No. That depends on the DAW and the MIDI interface.
