# gbBridge.c notes

The longer comments from `gbBridge.c`, moved here 2026-09-12 so the code reads cleanly. The code points at each as `// notes §k`. Verbatim and in file order; each is titled by what it documents.

## 1. file scope

THE BRIDGE ITSELF: a CoreAudio device on one clock, a DAW on another, and a ring, a resampler and
a drift loop between them. What used to be a 5,000 line C++ class is this file, gbMeasure.c and
gbState.c - plain C, with the VST3 wrapper reduced to the COM plumbing it has to be.

The substitution the whole plug-in rests on is smaller than it looks: process() consumes blocks on
a clock that is not the capture device's, which is exactly what the proof of concept's output
IOProc did. Everything underneath - SynthLib/audio/ring.c, drift.c, resampler.c - is the
same code, unchanged and shared with the command line tool.

## 2. `gb_lock_config_from_host()`

HOW LONG THE HOST'S OWN THREAD WAITED FOR configLock, said out loud when it is long enough to
see. getState(), setState() and setupProcessing() all take that lock, and the worker holds it
across an entire device close and open - so a reconfigure can block whichever thread the host
called on. In Ableton that thread is the main one, and it calls getState() for undo snapshots
on ordinary UI actions: the beachball CT reports.

This turns "occasional or regular spinning cursor" into a number with a cause beside it. If
these lines are absent while the cursor spins, the cause is somewhere else entirely and this
has ruled out the obvious suspect - which is worth as much.

## 3. `gb_publish_config_snapshot()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §10.

## 4. in `gb_snapshot_latency_frames()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §11.

## 5. `gb_latency_frames_measured()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §12.

## 6. in `gb_latency_frames_measured()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §13.

## 7. in `gb_report_latency()`

THE HARDWARE'S SHARE IS ADDED FOR THE INSTRUMENT, because that is what makes a recorded
part land on the beat. The host delays everything else to match, which is precisely the
job an External Instrument device does in Live with its Hardware Latency field.

Not for the effect: nothing is being played through it, so there is no round trip to
compensate and inflating its latency would only push a live input further out of place.

ONE TERM, NOT TWO. This used to add hardwareSamples and then offsetMs on top of it, which
made the panel incoherent: Measure wrote a figure you could not touch, beside a trim that
started at zero and existed only to correct it. The measurement now lands IN offsetMs, so
what is added is simply the correction in force - and adding hardwareSamples as well here
would count the round trip twice.

## 8. `gb_channel_for()`

WATCH THE BLOCK SIZE THE HOST ACTUALLY USES, which need not be the one it declared.

The ring's floor is computed from maxSamplesPerBlock, because that is all a plug-in is told
before it has to size anything. Ableton declares 512 and then calls with 128 - so the floor
came out at 768 frames where 384 would do, and the plug-in reported 26 ms of latency for a
job that needs 16.

So: watch for a couple of seconds, take the largest block actually seen, and if that leaves a
worthwhile amount on the table, ask the worker to retune. This runs on the audio thread and
therefore only ever raises a flag - the setpoint change and the message to the host both
allocate, and neither belongs here.

ONCE ONLY, and never upward. A latency change makes the host redo its delay compensation, so
doing it repeatedly would be worse than the latency it saves. If the gamble is wrong - a
larger block arrives later and underruns - the safety net below puts the conservative floor
back for the rest of the session and stops trying.
THE DAW PLAYS THE HARDWARE. Note data arrives as VST3 events and leaves as MIDI bytes on a
CoreMIDI destination; the audio comes back through the same capture path the effect uses.
That round trip is what makes this an instrument rather than a recorder.

Sent straight from process(), not queued. MIDISend is not strictly real-time safe, but the
alternative - handing the bytes to another thread - adds exactly the jitter that makes a
hardware synth feel loose, and every plug-in that drives external gear makes the same trade.

Continuous controllers, pitch bend and aftertouch do NOT arrive here: VST3 delivers those as
parameter changes via IMidiMapping, which is a separate piece of work and is why G2Alike's
controller implements it. Notes first.
0 keeps whatever the host sent; anything else forces the channel.

## 9. `gb_block_host_time()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §14.

## 10. in `gb_block_host_time()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §15.

## 11. in `gb_block_host_time()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §16.

## 12. in `gb_block_host_time()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §17.

## 13. in `gb_block_host_time()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §18.

## 14. in `gb_block_host_time()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §19.

## 15. `gb_send_controller()`

Back from a normalised parameter to the wire.
ON THE SAME CLOCK AS THE NOTES, and that is not a nicety. Half a stream stamped into the
future and half sent immediately is a stream that arrives out of ORDER - CoreMIDI delivers by
timestamp, so an "immediate" controller overtakes every note still waiting for its offset.
A bend that lands before the note it belongs to is heard as a glitch, not as a timing error.

## 16. `gb_observe_burst()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §20.

## 17. in `gb_observe_burst()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §21.

## 18. in `gb_observe_burst()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §22.

## 19. in `gb_observe_block()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §23.

## 20. `gb_send_latency_changed()`

TELLING THE HOST ITS LATENCY CHANGED, which it will not ask about on its own.

A host reads getLatencySamples() once, shortly after activation, and caches it until told
otherwise. Now that a fresh instance opens nothing, that reading is always zero - so
selecting a device later left Ableton compensating for nothing at all, and every track fed by
the plug-in sat late by the whole buffer.

Only the CONTROLLER can say so: restartComponent lives on IComponentHandler, which the
processor never sees. So it goes over the same connection the status slot does.

## 21. `gb_capture_callback()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §24.

## 22. `gb_start_worker()`

---- device life cycle, worker thread only -------------------------------------------------

The device is opened IN PROCESS for now. The feeder process this eventually wants - spawned
with posix_spawn so it inherits the host's microphone consent - is a robustness and sharing
move, not a correctness one, and splitting it out before there is a working plug-in to feed
means debugging IPC and DAW hosting at the same time with no baseline.

Everything here runs on the worker, never on the audio thread and never on the host's UI
thread. Opening a Core Audio device allocates, talks to a driver and can block for tens of
milliseconds; process() only ever asks for a change and carries on.

## 23. in `gb_worker_loop()`

SETTLE BEFORE ACTING - see GB_DEVICE_SETTLE_MS. Waiting here rather than in the
parameter handler keeps every route to a device change on one path: the panel's
arrows, the host's generic control and an automation lane all arrive as
gb_request_device(self), and all of them get coalesced by the same clock.

deviceDirty is not consumed until the wait is over, so a request arriving mid-wait
simply pushes the deadline out rather than being lost or acted on twice.

## 24. in `gb_worker_loop()`

SETTLE THE OFFSET BEFORE ACTING ON IT, the same shape as the device debounce above and
for the same reason: a burst of clicks should cost the host one delay-compensation
pass, not one per click. offsetDirty is not consumed until the wait is over, so a
click arriving mid-wait pushes the deadline out instead of being lost.

## 25. in `gb_worker_loop()`

THE MEASURED PIPELINE HAS MOVED FAR ENOUGH TO SAY SO. The reported figure follows a
live average now rather than a constant, so something has to notice when it has
drifted past the deadband - a device swap and a ring that has finally settled both
land here. The audio thread raises the flag; this is the only place that acts on it.

## 26. in `gb_worker_loop()`

WHERE THE NUMBER COMES FROM, every time it changes. A total on its own starts an
argument that only the breakdown can settle - "43.5 ms" is a ring, a device
buffer, a resampler and a measured round trip, and which of them is the big one
decides what to do about it. Twice now a figure has been questioned and the
components were only on the panel, where they cannot be pasted into a message.

## 27. in `gb_worker_loop()`

BEFORE gb_send_latency_changed(self), deliberately. That call is what makes the host
reactivate us and reopen the device, and gb_reconfigure(self) decides on reopen whether
to re-seed the offset. Writing the new value into the table first means the pair
is already up to date by the time anything looks at it.

## 28. in `gb_reconfigure()`

THE PARAMETER IS THE ONLY SELECTOR. It used to be one of two, with a saved UID as the
other, and they disagreed: the panel drew the parameter while the processor had opened
whatever the UID named, so the header said it was capturing a QU-24 while the device row
said Analog Keys and the audio was a Kronos. Three answers, all sincerely held.

The UID is still stored, and still keys the per-device settings - it is simply no longer
allowed to decide WHICH device. One selector, one answer, and the panel cannot be wrong
about it.
THE SAVED DEVICE FIRST while a restore is still pending, whatever slot the parameter
names. Resolving it also puts the parameter right, so the panel and the host stop
disagreeing with what is actually open.

## 29. in `gb_reconfigure()`

NOTHING IS OPENED UNTIL SOMETHING HAS ACTUALLY BEEN CHOSEN.

Every previous version of this opened SOMETHING on a fresh instance - first a hard-coded
Kronos, then whatever sat at slot 0 - on the reasoning that a silent plug-in looks broken.
That reasoning was wrong, and expensively so. Slot 0 on this machine is an iPhone
Continuity microphone, so loading a set woke it once per instance, synchronously, on the
host's main thread during load. Ableton stopped starting.

A plug-in has no business seizing capture hardware nobody asked it to. Idle until chosen
is both safer and more honest, and the panel says "no device selected" rather than naming
something the user never picked.

## 30. `gb_resolve_slot()`

Slot to device, skipping anything with no inputs - the same filter, in the same order, that
the editor and the controller use. One function so the three cannot drift apart again.
SLOT 0 IS "NONE", and every real device sits one higher.

Before this there was no way to express "nothing", which made two different states share one
value: a fresh instance that had chosen nothing and an instance that had chosen the first
device both read 0. The panel showed that as the first device's name while its own header said
"no device selected" - the plug-in contradicting itself in two lines of the same window - and
there was no way back to nothing once a device had been picked.

Devices moved UP by one rather than "None" being bolted on at the end, because 0 is the value
a VST3 parameter defaults to and the value a host restores when a project names no device. It
costs nothing on load: setComponentState() resolves a saved project by its device UID and
recomputes the parameter from that, so a saved set still reopens on the device it named. What
does shift is a recorded AUTOMATION lane of the device parameter, which would now name the
device one place earlier - accepted deliberately at v0.1.0 for a setup control nobody
automates.

## 31. `gb_publish_measurement()`

No configLock here, and it must stay that way - it is called from the worker's idle path and
from gb_store_measurement(self) after that has released the lock. So it publishes only what the
snapshot already holds; the snapshot itself is refreshed by whoever changed the config, under
the lock they were already holding.

## 32. in `gb_open_capture_locked()`

CLAMP THE CHANNEL REQUEST TO WHAT THE DEVICE ACTUALLY HAS, rather than letting the open
fail.

The channel settings persist per device, but the PARAMETER is global to the instance - so
selecting a 32 input desk, choosing channels 17/18, then switching to a two-channel synth
asks for channels that do not exist. device_open() refused, nothing opened, and the plug-in
appeared stuck on the last device big enough to satisfy the request. Silently refusing to
change device is a far worse answer than capturing the nearest thing that exists and
showing what happened.

## 33. in `gb_open_capture_locked()`

SAY SO IF THE REQUEST WAS TRIMMED. The clamp above is the right behaviour - capturing the
nearest thing that exists beats refusing to open - but on its own it left the panel and
the host showing a channel the device does not have while a different one was being
captured. The editor's arrows cannot reach an impossible value any more; a DEVICE CHANGE
still can, because the parameter is global to the instance while the channel setting is
per device. Same message the device slot already uses on the same kind of mismatch.

## 34. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §26.

## 35. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §27.

## 36. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §28.

## 37. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §29.

## 38. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §30.

## 39. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §31.

## 40. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §32.

## 41. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §33.

## 42. in `gb_open_capture_locked()`

ONLY WHEN THE PAIR HAS ACTUALLY CHANGED - see offsetUid/offsetDest for why. A reopen
of the same device must leave the live correction alone, or applying it would undo
it. A genuinely different device gets that device's own stored value, or zero if it
has never been measured: a correction belongs to the rig it was taken from, and
carrying it to another one is a whole round trip of error, not a small trim.

## 43. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §34.

## 44. in `gb_open_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §35.

## 45. in `gb_close_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §36.

## 46. in `gb_close_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §25.

## 47. in `gb_close_capture_locked()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §37.

## 48. `gb_minimum_setpoint()`

THE RING CANNOT GO TO ZERO, and it is worth being precise about why rather than treating it
as a tuning knob that happens to bottom out.

The device's callback and the host's process() are driven by different clocks and fire at
unrelated moments. In the worst phase alignment, process() is called immediately BEFORE the
device callback that would have supplied its samples - so the ring must already hold a whole
host block's worth of input, or that call underruns. It must also hold a device block, since
input arrives in whole blocks and nothing can be consumed from a block that is still being
filled. The filter needs its taps either side on top.

That floor is a property of block-based audio, not of this design: passing samples straight
through would mean a host block landing in a gap between device callbacks and getting
silence. It is also why hostMaxFrames is the host's MAXIMUM block size rather than its usual
one - the floor has to cover the largest block the host may ever ask for, even if it
normally asks for far less.

## 49. `gb_bridge_create()`

════════════════════════════════════════════════════════════════════════════
THE API THE WRAPPER CALLS

Everything above is the bridge talking to itself. What follows is the whole of its outside edge -
the calls gbPlugin.c makes, in the order a host makes them - and it is deliberately small. A block
becomes four calls, a saved state a block of bytes, and nothing in this file has ever heard of
either plug-in format.
════════════════════════════════════════════════════════════════════════════

## 50. `gb_bridge_set_active()`

ACTIVATION OPENS THE DEVICE SYNCHRONOUSLY, and that is the whole reason the host sees a sensible
latency figure.

A host asks getLatencySamples() shortly after activating a plug-in and then caches the answer; it
only asks again if told to, via IComponentHandler::restartComponent. Opening the device on the
worker meant latency was still 0 when Ableton asked, and it reported zero latency for ever after -
while a test harness that polls until it settles saw the real 2228 and looked perfectly healthy.
Both were right, which is what made it worth writing down.

setActive is not the audio thread, and it is where a plug-in is expected to do its expensive
set-up, so a blocking device open belongs here. The worker stays for CHANGES made while running,
which is where doing it asynchronously actually matters.

## 51. `gb_bridge_setup_processing()`

WHETHER THE HOST INTENDS TO RUN US FASTER THAN REALTIME, which it tells us here and nowhere else.
There is no reciprocal call - a plug-in cannot demand realtime, it can only declare OnlyRT in its
class subcategories and find out here whether that was honoured. Logged for exactly that reason:
it is the only evidence of what a host decided.

A bounce in offline mode cannot work. The ring is filled by a device running at one second per
second, so a host consuming it faster simply drains it, and the render comes out silent or in
pieces. Nothing in here can fix that; the flag exists so the panel can say so afterwards rather
than leaving a silent bounce to be puzzled over.

## 52. in `gb_bridge_setup_processing()`

UNDER THE LOCK. hostRate, hostMaxFrames, observedMaxFrames and observedFrames are all read by
the worker while it holds this - gb_minimum_setpoint_for() is built on the first two and
gb_retune() on the second two - and the worker is running by the time a host calls this. VST3
guarantees the AUDIO thread is stopped here, which is why the same fields are safe to touch
from gb_observe_block(); it guarantees nothing about a thread of the plug-in's own.

## 53. in `gb_bridge_setup_processing()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §9.

## 54. in `gb_bridge_latency()`

THE PUBLISHED FIGURE, not a fresh computation. A host may call this at any time on any
thread; recomputing meant reading setpointFrames, deviceLatency and nominalRatio - all plain
fields the worker rewrites under configLock during a device swap - so the answer could be
assembled from a half-updated set, and nominalRatio is a DIVISOR: observed as 0 mid-swap it
yields inf or NaN, handed straight to the host as a latency.

## 55. in `gb_bridge_block_begin()`

BEFORE ANYTHING THAT SENDS, and once. Every MIDI byte this block produces - notes,
controllers, the measurement's own note and its panic - is stamped from this one instant, so
the whole stream stays in order however the host chops its blocks up.

It is deliberately NOT the moment the block is heard - the host's output latency sits in
between - but that term cancels here and does not belong in the compensation: the audio comes
back through a ring read at the top of the same call, so both ends of the round trip are
anchored to the same clock and the difference between them is free of it.

## 56. in `gb_bridge_block_begin()`

ONLY WHILE THERE IS AUDIO. Blocks handed over before anything opens say nothing about what the
ring will have to cover, and a host - or a checker - that drives a burst of them unpaced while
nothing is open would leave a fictitious cycle length behind that the retune then treats as
settled for the rest of the session.

BUT "AUDIO" IS NOT "A DEVICE", and testing self->running here cost 2.0 ms in the host-input
mode (CT, 2026-09-09: measured 19.8, correct at 17.8). What the burst observation measures is
how the HOST delivers blocks - its own property, as observedMaxFrames' note says - and
gb_mean_callback_lead() is built on it. With no device open the observation never ran, the
lead came out 0, and the constant bias it exists to remove went straight into every
measurement. The comment on that subtraction in gbMeasure.c describes the same symptom on the
same synth: "both a KRONOS and an Analog Rytm recorded 4 ms early on exactly that".

## 57. in `gb_bridge_parameter()`

THE FIRST ONE AFTER A RESTORE IS THE HOST'S, NOT THE USER'S, and that
distinction is the whole fix. A host saves this parameter as a SLOT INDEX, and
an index is a position in a list that changes shape the moment a device is
unplugged - so the value restored with the project names whatever has moved
into that position, which on this machine is a Continuity microphone. Honour
the saved UID for that first value and let every later change through: a
later change can only have come from the user or from automation, and both
are deliberate.

## 58. in `gb_bridge_parameter()`

NO SHARED BUFFER. This used to snprintf the destination's name into a member
char array - on the AUDIO THREAD - which getState() then read from the host's
thread and gb_parse_state(self) wrote from it. The name is derivable from the atomic
above wherever it is actually wanted (gb_current_midi_name(self)), so the buffer that
was being raced over simply does not need to exist.

## 59. in `gb_bridge_parameter()`

The correction is part of the reported figure, so the host has to be told - but
NOT on this click. See GB_OFFSET_SETTLE_MS: the worker waits for the value to stop
moving and then tells it once, because each telling costs the host a full delay
compensation pass and this control is dialled in a dozen clicks at a time.

Nothing is computed here. What the latency becomes depends on state the worker
owns, and this runs on the audio thread before process() has even taken its
trylock, so the whole decision belongs on the other side of the queue.

## 60. in `gb_bridge_parameter()`

THE WORKER DOES THE REST. Going to Host input has to CLOSE whatever device is open -
leaving it running would hold hardware nobody is listening to - and coming back has to
open one again. Both are gb_reconfigure()'s job, and it is debounced like every other
route to it.

## 61. in `gb_bridge_measure_trigger()`

TRIGGER FROM ANY POINT, BUT ARM FROM THE LAST ONE. Both halves matter and they are not the
same question: the press has to be found wherever it lands in the block, while whether the
button is still DOWN is whatever it settled at. Arming from "was there a press" latched the
flag true - the editor's own release arrives in the same block - so the button worked exactly
once and then never again.

## 62. in `gb_bridge_measure_trigger()`

NOT LOGGED FROM HERE. synthlib_log_line() opens and closes the file on every call, and this is
the audio thread - three syscalls in the middle of a 2.7 ms block, at the exact moment a
measurement is about to start. It showed up as a resync during the run and the run then
discarded itself for not being clean: a measurement failing because of the act of
measuring. The worker logs it.

## 63. `gb_bridge_note()`

THE DAW PLAYS THE HARDWARE. Note data arrives as VST3 events and leaves as MIDI bytes on a
CoreMIDI destination; the audio comes back through the same capture path the effect uses. That
round trip is what makes this an instrument rather than a recorder.

Sent straight from the audio thread, not queued. MIDISend is not strictly real-time safe, but the
alternative - handing the bytes to another thread - adds exactly the jitter that makes a hardware
synth feel loose, and every plug-in that drives external gear makes the same trade.

## 64. in `gb_bridge_note()`

STAMPED WITH ITS OWN OFFSET, not sent on arrival. See gb_midi_send_at(): a block's worth of
notes fired at the block boundary is a bias of half a buffer, always early, and it grows with
every increase in the host's buffer size.

COUNTED, BOTH SIDES. "Notes are not getting through" has three quite different causes - the
host is not delivering them, the plug-in is dropping them, or the send is failing - and from
outside they look identical. The panel shows in/out, so one glance says which half to look at.

## 65. `gb_render_from_host()`

── Capturing from the HOST rather than from a device ───────────────────────

The External-Instrument mode: Live's own interface input arrives on the plug-in's side-chain, and
all this has to do is hand it back. No ring, no resampler, no drift loop - the host's input and
its output are the same clock, and reconciling two clocks is the only reason any of that exists.

SILENCE IS THE HONEST ANSWER when the host has routed nothing. A user who has chosen Host input
and connected nothing should hear nothing, not whatever a device left in the ring.

## 66. in `gb_bridge_render()`

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §38.

## 67. in `gb_bridge_render()`

WITH the callback lead, unlike the measurement's own subtraction. This figure
answers "how far behind the audio is where the host finally puts it", and the
frames already handed over inside this callback are part of that distance. The
measurement subtracts a round trip that is invariant to them - see the note on
gb_latency_frames_measured(self).

## 68. in `gb_bridge_render()`

BOUNDED BY THE ESTIMATE IT REPLACED, and this is not belt and braces.

A measured figure can be wrong in ways a constant cannot. The ring's occupancy is
read live, the frames-so-far-this-callback depend on a cycle boundary being
detected correctly, and either can be disturbed - a mis-detected boundary
accumulates a "callback" of arbitrary length, and a ring that has just been
primed or snapped reads full. The result reached a host as 41 ms of plug-in
latency where the setpoint says 20, which is far worse than the 4-9 ms error this
whole exercise set out to remove.

The pipeline genuinely cannot sit more than about one callback either side of
what the setpoint implies - the drift loop holds it there and the burst explains
the rest - so anything outside that band is a fault, not a measurement.

## 69. in `gb_bridge_render()`

NOTHING IS TOLD TO THE HOST FROM HERE ANY MORE. This used to raise a flag when
the measured pipeline drifted past the deadband, which is what drove the
reconfigure loop above: a latency change is an instruction to the host to
reactivate us. The measurement is for the panel and the log now, and the figure
the host is given changes only when something structural does - a device, a rate,
a buffer, a retune, the trim.

## 70. measurements by device buffer (`gb_measured_for()`, `gb_measured_nearest()`)

MEASURED 2026-10-04 (CT, Analog Keys through Overbridge, Live at 256 throughout): with GenBridge's own device
buffer at 128, 256 and 512 frames, Measure found a hardware share of 617, 606 and 1058 frames. The model -
the hardware share is constant, the pipeline is ours and already netted off - holds from 128 to 256 and
fails at 512: Overbridge adds about 450 frames of its own there, which nothing it reports predicts.

So a measurement is keyed by the device buffer too (`tMeasured.frames`, saved as `hwf=frames,hw,offset,...`;
an older project's `hw=` line loads as frames 0, which fits any buffer exactly as before). Opening a device:
that buffer's own measurement is used as it stands; failing that the pair's measurement at the nearest buffer
is carried over - the model's estimate, the hardware share unchanged and the pipeline recomputed - and the
panel says so in amber beside the offset ("est. from 256 - re-measure"). Measuring at the new buffer, or
nudging the offset there, makes it that buffer's own entry.

## 71. a buffer the device is slow to take (`framesRetryAtMs`, `framesWaitFor`)

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §5.

## 72. a device picked by hand takes the Buffer the panel shows (`deviceChosenByHand`, `shownFrames`)

REPORTED 2026-10-04 (CT): a new instrument on the Kronos showed Buffer 32 but opened the device at 512, until 256
and then 32 were picked by hand. Nothing failed - the log shows no size asked for at all. A new device's
settings start at frames 0, "leave it alone" (gbState notes §2), and the Buffer parameter's default (32) never
reached the bridge because a host does not send a parameter still at its default; so the panel promised a size
nothing applied.

Now the bridge keeps the Buffer the panel shows (`shownFrames`, GB_FRAMES_SHOWN_DEFAULT until the host sends
one), and when a device is picked BY HAND and has no size of its own
yet, the open asks it for that. gbState notes §2's reason - changing a device during LOAD wedged a DAW - is
untouched: a project load restores what was saved and a first, host-sent device parameter changes nothing; and
a device running for anything else is left alone whatever is asked (§34). The rate is not done the same way
(its default is 48 kHz and a rate change is the more intrusive): open question for the owner.

"By hand" is every device parameter except the host's first re-send of a restored project's device (§57):
a fresh instance's FIRST pick is the user's - there is no saved device pending - and that is the case CT
reported, which "any delivery after the first" would have missed.

## 73. the open's slow half runs without configLock (`gb_open_capture_locked()`, `reconfigLock`)

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §7.

## 74. a changed device list follows the device, not its slot (`deviceListChanged`)

CT, 2026-10-09: "sometimes GenBridge forgets the last audio device it was using." The log showed it
mid-session: running on HELIX Audio as slot 4, a hot-plug reconfigure re-resolved slot 4 against the
new list - where the MacBook Pro Microphone had moved into fourth place - opened the microphone, and
saved it as the project's device; the next session faithfully reopened the microphone. A slot is a
POSITION in the list of input devices, and the list reorders whenever macOS adds or drops one (an
iPhone or AirPods microphone coming and going is enough).

Now the hot-plug watcher marks the list as changed, and a reconfigure that was not a new choice
(the wanted slot is still the one last opened) resolves the open device's UID instead: moved -> follow
it and tell the host the new slot, so the parameter agrees; gone -> wait for it by UID, exactly as a
reopened project waits for an absent device (savedDevicePending), instead of opening whatever now
holds its number. A slot chosen by the user or by automation still means that slot.

## 75. a device's rate and buffer are shared by every GenBridge in the host (`gShared`, `sharedDevice`)

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §6.

## 76. an absent saved MIDI destination is waited for by name (`gb_restore_midi_destination()`, `midiNamePending`)

FIXED 2026-12-16. A project names its MIDI destination, and the destination list is a list of
slots that changes shape with every synth switched on or off. A name that was not in the list
used to leave `midiDestination` where it was - slot 0 on a fresh instance - so a project opened
with the synth off played its notes into whatever port came first. The audio side had the same
fault and was fixed on 2026-09-01; this is the MIDI half, on the same pattern.

Now the bridge holds the wanted NAME, sets the destination to -1 (nothing is sent) and
publishes `waitingForMidi`, which the panel shows as "waiting for <name>". While it waits, the
worker wakes once a second (`GB_MIDI_WAIT_POLL_MS`), re-reads the list and adopts the name the
moment it appears, telling the controller its new slot (`gbMidiSlot`). A save while waiting
writes the awaited name, not "-", so the project keeps naming its synth.

THE HOST'S STORED SLOT IS NOT A CHOICE (as §57 for the device). A host restores the parameter
as a slot index and may re-send it every block; while waiting, the first value delivered is
recorded as stale and it, and every re-send of it, is ignored. Any other value is the user's
pick or automation, and ends the wait. Picking the very slot the host had stored does nothing
until something else is picked - an edge accepted for a rule that is otherwise this simple.

## 77. a controller goes on the wire only when its value moves (`lastWire`)

FIXED 2026-12-16. `gb_send_controller()` sent a message for every delivery of a controller
parameter, and a host may re-send every parameter every block - one message per controller per
block, crowding the notes on a slow MIDI link. Each wire channel's controllers remember the
value last sent (7 bits, or 14 for bend), and an unchanged one is dropped. A new destination
has heard nothing, so changing it forgets the lot; the cache is kept per WIRE channel, so a
forced channel switching back and forth still re-sends what that channel has not heard.
AUDIO THREAD ONLY, like the send itself.

## 78. the host is told when the names change (`gbTitles`)

FIXED 2026-12-16. The device and MIDI destination parameters are lists whose ENTRIES are the
machine's devices, and a host reads a list's names once and caches them - so after a hot-plug
the editor's own panel was right and the host's generic panel and automation lane still showed
the old names (findings 2026-09-02). Both hot-plug paths - CoreAudio's device-list listener and
CoreMIDI's setup notification (`gb_midi_watch()`) - now send `gbTitles`, and the instance
answers with `synthlib_plugin_param_titles_changed()`: VST3 `restartComponent(kParamTitlesChanged)`,
an Audio Unit's ParameterList listeners. The MIDI notification also wakes the worker, so an
awaited destination (§76) is adopted at once rather than at the next one-second look.

## 79. what a late callback does not mean (`gb_frames_ahead()`, `burstAhead`)

In SynthLib since 2026-12-28, with the code: `captureBridge.md` §4.

## 79. Playing out (2027-01-02)

SynthLib's captureBridge notes §39 have the mechanism. Here: `gb_turn_direction()`, on the worker, exchanges the two
devices when the role turns and has the next open send the device's own settings to the panel, which still shows the
other one's. No latency is reported in this role: what the host gets is silence, or its own sound at once, so there is
nothing for it to compensate. Extra Latency is left out for the same reason. The panel's Delay row says what it is.

## 80. A rate changed by something else (2027-01-02)

captureBridge notes §44. The device is opened again: at the rate chosen here, or following the new one where none was.

## 81. Playing out: which device (2027-01-02)

`gbOutputs.c` has the list and its rules; here is when it is looked at. Every reconfigure in the play-out role asks for the
first connected device (`gb_follow_outputs()`), except when one was just picked by hand, which plays and then goes above the
other connected ones, or when None was picked, which holds until something else is.

**A more preferred one that is back waits for the host to stop**, as a move is a gap. `hostPlaying` is the transport's;
`gb_bridge_transport()` asks for another look when it goes off. A change made with Up or Down acts at once.

**Forgetting the one in use** lets go of its name too (`gb_let_go_of_forgotten()`), or it would be waited for and opened again. The next
connected one is then taken at once, playing or not. With none connected the slot is None; with nothing left in the list it is saved as
None, as a project without a list starts from this Mac's. Forgetting any other moves nothing.

**Another device coming or going does not touch the one in use.** The list change used to close and open the device whatever it
was about. In this role `deviceAsked` tells a request (a rate, a buffer) from a look, and a look that ends at the device that
is open, by its CoreAudio id, changes nothing. A device that came back has a new id, so it is opened again. Capture still reopens.

The controller reads the same list out of the saved state (`gb_most_preferred()`), so the slot the host restores is the one opened.
