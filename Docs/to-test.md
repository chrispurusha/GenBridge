- ***ABSENT MIDI PORT WAITED FOR, CONTROLLERS ONLY ON CHANGE, HOST TOLD OF NEW NAMES, BYPASS (2026-12-16)*** - gbBridge notes §76-78, gbParams notes §7. vst3check covers the absent port with no hardware (restored, nothing sent, adopted when the port appears) and auval passes all three units. TO CHECK in Live: open a project with the KRONOS off - the panel says "waiting for KRONOS SOUND", notes go nowhere; switch it on - it plays. Hot-plug an interface - Live's own device list for GenBridge shows the new name. Host bypass on the effect passes the track's input, on the instrument goes silent with no hanging notes; un-bypass is instant.
- ***MONITOR: ANY AUDIO UNIT EFFECT IN THE PATH (2026-12-22)*** - gmInsert notes. Click the Plug-in row: a menu by maker. Choose
  one: the routing restarts with it, "Edit Plug-in" opens its window, the latency line has its share. Choose another and
  come back: the first is as it was left. None: dry. Loaded and rendered offline (50 effects, 48 and 96 kHz) and the window driven
  with no device open; NOT yet heard through real devices.
- ***MONITOR: HELIX NATIVE IN THE PATH (2026-10-16)*** - gmInsert notes. Plug-in row, Line 6, Helix Native: the routing restarts with
  Helix in it; "Edit Plug-in" opens its editor; change the preset, Stop, Start - the preset comes back (settings saved
  as helix-native.plist, like a DAW's project); quit and relaunch - still there. None: dry again. Loaded and rendered
  offline only so far - not yet heard through the Helix -> QU-24 route.
- ***MONITOR: HELIX EDITOR REOPENS DRAWN (2026-10-17)*** - gmInsert notes §4. Edit Plug-in, close its window, Edit Plug-in
  again - several times, and after a Stop/Start: it opens drawn every time (it could open blank until a restart).
- ***MONITOR: INPUT TRIM BEFORE HELIX (2026-10-16)*** - gmEngine notes §9. Two bars, Input trim and Output trim. With
  Helix Native on, raising the input trim drives Helix harder (more gain on a drive patch) while the output trim
  only changes the level; with Helix off the two act as one gain. Both saved and restored.
- ***TRIM TO +12 dB, IN DECIBELS (2026-10-16)*** - poc/trim.h, trim.h notes §1. Plug-in and Monitor: the Trim bar reads in
  dB, -48 to +12 with its bottom "-inf dB", 0 dB at four-fifths of the way; +12 dB is audibly louder than the old top
  (+6). The host's own Trim parameter shows dB. An existing project and the Monitor's saved trim (1.98) come back at
  the same level, now reading +5.9 dB.
- ***MONITOR: DISPLAY ALWAYS STARTS RUNNING; INPUT RATE ROW (2026-10-16)*** - gmDraw notes §7, gmEngine notes §8. Pause the
  display, quit, reopen: the window draws at once. New Rate row under the input: pick 48000 with the input not used by
  anything else - the stats line reads it, and Stop puts the device back; with the DAW holding the device it is left
  alone and the panel says "buffer and rate were left as they are".
- ***TWO GENBRIDGES ON ONE DEVICE SHARE ITS BUFFER (2026-10-09)*** - gbBridge notes §75; vst3check --shared passes on the
  CalDigit. In Live: two capture instances on the Helix, set one to 16 - both panels should read 16 with no "shared",
  the log "shared device: told 1 other GenBridge(s) it is now 16 frames". Remove one: the other keeps 16. Remove
  both: the Helix goes back to what it had. A device that is Live's own interface must still be left alone.
- ***DEVICE LIST CHANGES NO LONGER SWAP THE DEVICE (2026-10-09)*** - gbBridge notes §74. With GenBridge capturing the
  Helix in Live, make the input list change: connect or disconnect another audio device (AirPods, iPhone in
  Continuity range, a USB interface). It should stay on the Helix; /tmp/genbridge.log says "device list changed:
  ... moved from slot N to M - following it". Unplug the Helix itself: "is gone - waiting for it", panel waits,
  plugging it back reopens it. Save and reopen: the Helix comes back.
- ***ALIGN A RECORDING (2026-10-09)*** - gbAlign notes §1; step by step in Docs/live-recording-setup.md. Busy Live set:
  GenBridge effect on the Helix track (Track Delay 0, Extra Latency 0); on the recording track (Audio From that track,
  Post FX, Monitor IN, output Sends Only, armed) a second GenBridge effect with Role "Align a recording". Play: within a
  few seconds it should read "N ms late - correcting", then "aligned", and the capture panel's Extra row should show N
  "set by Align". Record against the click: on the beat, monitoring immediate. Then: with Monitor Off does it say
  "nothing arriving" (does Live run a track's devices with monitoring off)? Remove a heavy plug-in, press Re-align: the
  figure drops. Change latency while not playing, then play - "still late after the change" means Live needs a
  transport restart to re-read latency. Save and reopen: both roles and the figure come back.
- ***EXTRA LATENCY ON THE EFFECT PANEL (2026-10-09)*** - the "Extra" row: [<<] [<] [>] [>>] step 10 ms and 1 ms; the value is saved with the project and matches the host's generic parameter.
- ***MEASURE: TB-03 ON ITS CHANNEL, AND "THE DEVICE COMPENSATES" (2026-10-08)*** - gbMeasure notes §20, §21. In Live:
  GenBridge Instrument on the TB-03 with MIDI Channel 13, press Measure - the panel should read "0 ms - the device
  compensates its own latency" and the correction line "none needed"; record a part and it should land on the beat.
  Save, reopen: still says it. A synth that genuinely lags (Analog Keys, Kronos) should measure exactly as before.
- ***GENBRIDGE MONITOR (2026-10-08)*** - Docs/code-notes/gmEngine.c.md. Helix 1-2 -> QU-24 29-30 at 32 samples ran
  2.5 min with no dropout, 9.5 ms by the reported figures (devices 3.8, bridge 5.7). CHECK by playing: no clicks
  over a long session; unplug and replug the Helix - it should say "waiting" and come back by itself; quit and
  relaunch - it reopens on the same routing; with GenBridge recording the Helix in Live at the same time, the
  monitor leaves the Helix's buffer alone and says so. Does the latency feel like ~10 ms?
- ***NO SPINNER ON A SLOW DEVICE (2026-10-04)*** - gbBridge notes §73. Analog Keys in Live: pick it, change its
  Buffer, switch to the Kronos and back - no spinning cursor, and audio comes back each time. While a
  switch is in flight, save the project or press undo: no hang (a save mid-switch records the previous
  device, which is honest). Two instances on different devices switched in quick succession: both settle.
- ***MEASURE: NINE TRIPS, OUTLIERS SET ASIDE (2026-10-04)*** - gbMeasure notes §19. Measure takes about 4.5 s now;
  the log's "measured: N of 9 trips used" shows how many counted. The figure is the FASTEST trip that
  counts: takes through the Analog Keys should land on the beat or a fraction late, never early.
- ***PICKED DEVICE TAKES THE SHOWN BUFFER (2026-10-04)*** - gbBridge notes §72. New GenBridge Instrument, pick the
  Kronos (Buffer showing 32): the log says "device picked by hand: asking it for the panel's 32 frames" and
  the device opens at 32 - no re-selecting. Reopen a saved project: its saved Buffer, nothing asked otherwise.
- ***BUFFER RETRY (2026-10-04)*** - gbBridge notes §71. Add a new GenBridge Instrument, pick the Analog Keys
  at 32: within ~10 s the device should show 32 without re-selecting (/tmp/genbridge.log: "watching",
  then "device took 32 frames after N s"). Held at another size by another application: it waits 15 s,
  then leaves it.
- ***MEASUREMENTS PER DEVICE BUFFER (2026-10-04)*** - gbBridge notes §70. Instrument with the Analog Keys:
  Measure at 128, switch the Buffer to 512 - the offset row says "est. from 128 - re-measure" in amber;
  Measure there and it clears; back to 128 and the 128 measurement returns as it was, no warning. Save and
  reopen the project: each buffer keeps its own. An older project opens with no warning at any buffer.
GenBridge TO TEST

Finished code that is built but not yet checked against a real host or real hardware.
Confirmed -> delete the line. Check failed -> move it to todo.md.

- ***THE PANEL VIEW IS SYNTHLIB'S (2026-09-11)*** - gbView.m is gone; the editor is SynthLib/plugin/synthlibPanelView.m drawing gbDraw.c, shared with MidiSyncTool, with GenBridge's own class name (GenBridgePanelView). Checked offline: the editor is pixel-identical before and after in tools/vst3host, auval passes on GBfx and GBin, and vst3check passes. STILL TO CHECK in Live: clicks, the drop-downs, a live resize, and that the panel stops repainting when its window is covered or minimised; and with an effect and an instrument both open, Measure and Offset still work on the instrument.
- ***VST3 AND AUDIO UNIT, ON SYNTHLIB'S SHARED WRAPPERS (2026-09-11)*** - gbVst3.cpp and gbEditor.mm
  are gone; plugin/gbPlugin.c describes the bridge to SynthLib/plugin/, and ./do-plugin builds
  GenBridge.vst3 and GenBridge.component (aufx GBfx CPur, aumu GBin CPur). Checked offline:
  tools/vst3check 91/91, auval clean on both components, both editors open in tools/vst3host and in
  G2Alike's tools/auhost. STILL TO CHECK in Live: (1) an existing set reopens on the same devices, MIDI
  destination and offset - the class ids are unchanged and the saved state is byte-identical; (2) two
  instances on two tracks each show their OWN figures and their own values; (3) Measure arms and
  re-arms; (4) the editor comes back at the size each set left it; (5) pedal, bend and mod wheel
  reach the hardware on the right channel - pass-throughs now send EVERY point in a block rather
  than only the last. In Logic: the Audio Unit loads (sandboxSafe is false, so it may be hosted out
  of process), the instrument's side-chain can be fed, and a bounce reports "rendering offline".

- THE CALLBACK LEAD IN HOST-INPUT MODE (2026-09-09, predicted and unconfirmed). Re-measure the same
  synth in the same arrangement: the figure should now come back near 17.8 ms rather than 19.8, and
  the take should land with the trim at zero. /tmp/genbridge.log carries "measure: callback lead N
  frames (host burst B, this call C)" - B 256 and C 64 would confirm the arithmetic on the rig. If
  the figure is unchanged at 19.8, the lead is not the term and the 2.0 ms is something else.
- SUPERSEDED, kept for the reasoning - HOW EARLY, IN SAMPLES (2026-09-09). The External-Instrument mode measures 19.8 ms through a Kronos
  and the take lands slightly early - the double-count of Live's own input path that was predicted
  when the mode was built. Record a take against a click with the measured figure in force, read the
  offset in SAMPLES, and compare it against Live's buffer size. Equal means the term is identified
  and can be subtracted with a reason; not equal means the trim stays the answer and the figure is
  right as measured. This is the one measurement standing between the mode and being finished.
- MEASURE IN HOST-INPUT MODE (2026-09-09, second attempt - the first did nothing because the
  measurement tested "is a device open"). Press it with the synth routed in: the settle, floor and
  listen phases should run and a figure should come back. If it still does nothing, the log now has
  the reason - and if it says nothing at all, the trigger is not reaching the processor.
- THE ROUTING QUESTION THE TWO-TRACK SETUP RAISES: with a traditional External Instrument on the
  track feeding our side-chain, LIVE is compensating that track by its own Hardware Latency field
  while we measure through it - so the figure is the synth plus the interface MINUS whatever Live has
  already taken off. Set that field to 0 while measuring, or feed our side-chain from the hardware
  input directly, which is the arrangement the mode exists for.
- THE EXTERNAL-INSTRUMENT MODE, END TO END WITH A SYNTH (2026-09-09). Set Source to "Host input",
  route the interface input carrying the synth into the plug-in's side-chain, and play: audio should
  pass through with no device opened - the Device, Rate, Buffer, Mode and Input rows greyed, the
  header green and reading "external instrument". /tmp/genbridge.log should show a HOST INPUT line
  with signal PRESENT the moment audio flows.
- THEN PRESS MEASURE IN THAT MODE, which is the whole point of it: a figure should come back for the
  synth and the interface with no ring or converter of ours in it. Compare it against the same synth
  measured the old way (Source = an audio device, same interface): the two should differ by roughly
  the ring and the device buffer, and the host-input one should be the smaller.
- AND THE QUESTION THAT ONLY A RECORDING CAN ANSWER: whether the measured figure should be reported
  in FULL. The round trip in this mode includes the host's own input path, which Live may already
  compensate - so the correction may double-count it. Record a take against a click with the measured
  figure in force and look at where the transient sits; if it lands early by about Live's input
  buffer, that term has to come off. Live's "Keep Latency" setting is part of this question (see the
  2026-09-07 entry).
- THAT A SESSION IN THE MODE REOPENS IN IT: save with Source = Host input, reopen, and confirm the
  panel comes back on Host input with the device rows still greyed. The state carries a source=host
  key; a project saved before today has none and must come back on a device.
- THE SIDE-CHAIN PROBE IN LIVE (2026-09-09), which decides whether the External-Instrument mode is
  buildable at all. touch /tmp/genbridge-log, put the GenBridge INSTRUMENT on a MIDI track, and look
  first at whether Live offers the input at all - a side-chain / "Audio From" chooser on the
  device, naming an interface input. Route one in, play something audible into it, and read
  /tmp/genbridge.log for the HOST INPUT lines. Three outcomes, and they mean different things:
    numInputs 1, buffers yes, signal PRESENT  -> build the mode; the rest is passthrough and panel
    numInputs 1, buffers yes, signal none     -> Live routes but sends silence: check the routing,
                                                 then whether silenceFlags is set (it is logged)
    numInputs 0, buffers NO                   -> Live will not feed an instrument's aux bus. The
                                                 mode needs another shape - most likely the EFFECT
                                                 variant gaining the MIDI half rather than the
                                                 instrument gaining audio
  Also worth noting whether an activateBus line appears, and whether Live's own log complains about
  the bus layout: ~/Library/Preferences/Ableton/Live */Log.txt.
- THAT THE PROBE COSTS THE SHIPPING PLUG-IN NOTHING: the same session should behave exactly as
  before in every other respect - a device opens, audio flows, the measurement runs. The only new
  thing is a bus nothing is connected to, and one log line.
- THE C CONVERSION (2026-09-09), which is verified everywhere except in a host: vst3check is line
  for line what the C++ build produced, the editor screenshots are byte-identical and 35 of 50 moved
  functions normalise to the original exactly - but nothing has been loaded into Ableton. Open a
  saved session with two instances, confirm each opens its own device once, the panel figures move,
  the meters run, Measure produces a figure and the saved state comes back. See findings 2026-09-09.
- THAT THE SAVED FORMAT STILL ROUND-TRIPS THROUGH A REAL PROJECT, which is the one thing the
  conversion rewrote rather than moved: the blob parser and writer went from std::string to a byte
  walk. vst3check covers a v3 blob and the version-1 and -2 paths are UNEXERCISED - open a project
  saved by an older build if one still exists, and confirm the device, buffer and trim come back.
- Note timing vs host buffer size (the reason recorded parts crept earlier as the buffer grew), and the reordering that followed the first attempt at it: events are stamped with their own sampleOffset, blocks computed back to back in one callback are stamped a block apart rather than together, and CCs/bend/pressure go out on the same clock as the notes. Both halves have vst3check checks, so what needs a real host is the EAR: play repeated notes and a bend through a hardware synth at 128, 512 and 2048 and confirm nothing cuts, sticks or arrives before the note it belongs to. Then record a quantised clip at all three and confirm the transient sits in the same place
- Ring size at the FIRST open after a save: set the buffer, save, reload, and confirm from /tmp/genbridge.log that the ring opens straight at 880 with NO "retuned UP" line and no second reopen - the callback size is now saved with the project. Then change Live's buffer size and confirm it retunes to the new value rather than trusting the stale one
- THE 4 ms: record through both synths again with the measured figure in force and the trim at zero. The measurement no longer carries the mean callback lead as a bias, which on this rig moved an Analog Rytm from 12.5-13.5 ms to 8.9-9.9 - so a take that was 4 ms early should now land. If a residual remains it is the synth's own attack against the detector, which is what the trim is for
- Ring size on project load: confirm the Rytm now comes up at setpoint 880 for a 64 frame device buffer rather than 560, with no need to switch the buffer away and back, and that a retune still survives a reopen (the panel's ring figure should not jump back up after Live reactivates the plug-in)
- Project load with two instances: confirm from /tmp/genbridge.log that each device is opened ONCE at "frames 64" without a manual set, that "reopening the same device - leaving its buffer alone" appears instead of "restored device settings: 512 frames" between reconfigures, and that the panel never shows 512
- THE REGRESSION FIX: reload the project and confirm from /tmp/genbridge.log that there is now ONE reconfigure per instance rather than one every 1.5 seconds, that "latency now N samples" appears once and not repeatedly, and that the device stays at 64 instead of flapping to 512. The reported figure should sit around 1257 samples (26 ms) for the Rytm - ring 560 + device 64 + filter 32 + measured 601
- What in the Live session has the KRONOS running: most likely Live's own AUDIO INPUT DEVICE, which is chosen separately from its output, so a session on a QU-24 output can still hold the KRONOS as its input. Point Live's input elsewhere (or set Live's buffer to 64) and confirm GenBridge's panel then reads plain "64 samples" with reported latency around 1124 samples
- Buffer request confirmed rather than assumed: open the two-instance project and confirm the panel now shows "64 samples" with no "(device gave 512)" beside it, and that no manual set is needed. If the message still appears, it is now genuine contention rather than the async race - the log says which, and names the other GenBridge if that is what has it
- Spinning cursor: the panel no longer enumerates CoreAudio or CoreMIDI on a timer, only when a hot-plug notification says the list changed (with a 30 s belt-and-braces re-read). Leave a panel open in a busy session and confirm the beachball is gone, and separately that plugging a synth in or switching one on still updates both drop-downs within a second or two
- Ring underruns at a small device buffer - THE GLITCH. Reproduced outside Ableton on the KRONOS at buffer 64 with a four-block callback (45 underruns and 44 resyncs in two seconds) and zero after the fix, but that was vst3check driving the blocks. Run a real Ableton session at buffer 64 and watch the panel's under/resync counters stay at 0 while you play; then try 128 and 512 device buffers, and Live buffer sizes either side of 512
- Measure on a DRY percussive preset, and compare against a reverbed one. A decaying tail inflates the detector's floor, which fires it late into the attack and over-states the synth - that was 6 ms on a KRONOS (findings 2026-09-08 (5)). The floor is now taken from the last third of its window; confirm a reverbed preset now measures close to a dry one, and that "N of 5 trips used" in /tmp/genbridge.log reads 5 on a dry sound rather than 1
- THE ONE THAT MATTERS: record a quantised clip through both synths and confirm the transients land on the grid with the MEASURED figure in force and the trim at zero. The reported latency now follows a smoothed measurement of the pipeline instead of the ring's setpoint, which was 4-9 ms too big on a bursty host - that was the over-compensation. Watch "told" against "actual" on the panel while it runs: they should stay within a millisecond or two of each other
- Latency measurement repeatability: Measure now plays five notes, drops the extremes and averages the rest, and prints the range beside the figure. On the KRONOS three consecutive runs gave 9.73 / 9.94 / 9.73 ms with a per-run trip range around 1 ms. Confirm in Ableton that repeated presses agree, and that the range shown is the synth's own jitter rather than something moving underneath it - /tmp/genbridge.log has the per-run detail including "ring F of S"
- Test Note stepper on the Latency row: four arrows, [<<] an octave and [<] a semitone either way, C-2 to G8, note 0 named C-2 (middle C is C3). All four verified under vst3host (C3 -> C2, C3 -> C4, C3 -> B2). Set it to C-2 for an Analog Rytm and confirm Measure triggers a pad and returns a sensible figure; confirm the note survives a project save and reload, and that a host's generic panel shows the same name- Fine and coarse arrows on the In use row: [<<] [<] reading [>] [>>], 1 ms outer and 0.1 ms inner, snapping to a tenth. All four slots verified under vst3host, but confirm the hit areas feel right under a real pointer and that a coarse click on a measured (not round) figure lands on a tenth
- Absent saved device now waits instead of opening slot 0 - verified in vst3check against the plug-in's log, but NEVER on real hardware: open a project that uses the USB interface with it unplugged, confirm silence and a "waiting for <name>" header, then plug it in and confirm it connects on its own without touching a control
- Hot-plug watcher (device_watch_list, poc/device.c) - never exercised with a device actually appearing or vanishing; also confirm several GenBridge instances in one set all react
- Panel "waiting for <name>" header and the Device row showing the saved name - the code path was never rendered, since no absent-device state was reachable in vst3host
- Editor resize: bottom-edge drag should no longer fight back, and the CONTENTS should follow the window continuously rather than snapping at the end - the view-follows-parent half is proven (vst3host, parent grown with no onSize call), the no-implicit-animation half is not; needs a real live drag
- SynthLib CATransaction change affects G2Alike and SynthPatchLibEdit too, both of which resize a real window - check neither has picked up a redraw or scaling fault
- Whole window jumping to another size and back mid-drag: not seen since checkSizeConstraint() was made history-free (CT, 2026-09-01, "no longer seems to be oscillating"). Intermittent to begin with, so keep an eye on it - if it returns, touch /tmp/genbridge-log, reproduce, and read the [editor] lines in /tmp/genbridge.log
- Untried lead if it is still rough: gPresentInTransaction is TRUE for the plug-in and FALSE for G2Alike, so only the plug-in blocks on waitUntilScheduled inside AppKit's drag loop - try the async present path, accepting that geometry and content then decouple
- attached() asking for the remembered size through plugFrame->resizeView() - does nothing in a host that honours getSize(), so it needs a host that does not
- Editor stops repainting when it cannot be seen (gbView.m): start/stop plumbing traced under vst3host, but the OCCLUSION TRANSITION itself was never scripted - minimise the plug-in window in a real host and watch Activity Monitor
- Editor size remembered across sessions - round-trips in vst3check, but hosts differ over when they call controller setState/getState and some manage window size themselves; needs a real Ableton session closed and reopened
- editorView use-after-free fix (editor_gone callback) - close path runs clean under vst3host, but the crash it prevents was in the status/parameter-notify paths after the editor closes; open the editor, close it, leave the set running and change a device
- Offset debounce (GB_OFFSET_SETTLE_MS, 400ms): the value should follow every click immediately while the HOST is told only once the clicking stops. Nudge the offset a dozen times quickly on an instrument with a device open and confirm the readout keeps up, the session does not hitch per click, and the correction has actually landed once you stop
- Drop-downs on ALL SEVEN rows (Device/Rate/Buffer/Mode/Input/MIDI Out/Channel), arrows only on the offset, and "None" as the default and as a selectable device: menu render, selection and the return to None are all proven under vst3host, but HOVER HIGHLIGHTING is not - vst3host's synthetic click posts no pointer motion, so the NSTrackingArea path has never run. Open the menu in a real host and confirm items light under the cursor, and that the highlight does not stick after the menu closes
- Selecting "None" on a RUNNING bridge should close the device and leave the panel showing None with no audio - resolve_slot(0) returns false so reconfigure() takes its existing close-and-stay-closed path, but vst3host never activates a processor so that half was never executed
- Menu scrolling (SynthLib contextMenu.c): open the instrument's MIDI Out list, confirm the chevron strips appear only in the direction there is more, that HOVERING an edge scrolls continuously (never exercised - vst3host's synthetic click posts no pointer motion), that clicking a strip pages, and that the last item is clickable once the bottom strip goes inactive
- vst3check now proves the instrument's MIDI path with NO hardware: it creates its own virtual CoreMIDI destination, points the plug-in at it by name, pushes a note event through process() and reads back what arrived (2026-09-08). Currently returns 90 40 66 / 80 40 00 - note on and off, right pitch, right velocity. If host MIDI ever appears not to reach the hardware, run this FIRST: it separates the plug-in's half from the host's routing, which is the half no test here can see.

- [ ] **Tempo changes in Live (2026-12-22).** Swing the tempo hard while playing through GenBridge. It should not
  drop out or change its latency. With `touch /tmp/genbridge-log`, `/tmp/genbridge.log` says "buffer started
  again" or "retuned UP" if it does (gbBridge notes §79). Checked only against a simulated host so far.

- [ ] **The engine moved to SynthLib (2026-12-28).** GenBridge should be just as it was: open a set that uses it, play, change the buffer size and the
  device. Six simulated sessions gave the same output before and after, and the Analog Keys opened with the same latency; not yet tried in Live.

- [ ] **Play out of a device (2027-01-02).** README, "Playing out of another device"; gbParams notes §8. In Live, set to some other device or rate: GenBridge last on
  Main, Role "Play out of a device", choose the card. The mix comes from the card, Live's own output carries it too until *Pass on to host* is Off, under and resync stay 0 for a long play, and the Delay
  row reads about 15 ms. Then: export (the file holds the mix), unplug the card (the mix goes to Live's output) and plug it back, turn the role to Capture and back (each has
  its own device), save and reopen. Checked so far only from tools/vst3check, on the CalDigit at 48 kHz and the speakers at 44.1 kHz.
- [ ] **Shorter, steadier buffer (2027-01-02).** captureBridge notes §40-44. Captures report about 1.5 ms less latency at 48 kHz. In a busy set: under and resync stay 0, no click
  on saving, and the latency no longer changes by itself. The same for the Monitor at its smallest buffers.

- [ ] **Guides in the Help menus (2027-01-02).** GenBridge's Help menu opens the two guides on GitHub, GenBridge Monitor's likewise (they are there once pushed).
- [ ] **GenBridge Clock from the Help menu (2027-01-02).** Install, Update and Remove: the question, macOS's password window, the answer at the end. Tried only with a stand-in for the password step. In Live too, which may not allow it.
- [ ] **GenBridge Clock from the .dmg (2027-01-02).** The setup script beside it, run by the Read Me's line: tried with a stand-in for `sudo`, not with a real password or a Mac that loads it.
- [ ] **GenBridge Clock (2027-01-02).** Docs/playing-out.md. `./do-clock install` (password; all sound stops for some seconds): does this macOS load it, signed ad hoc? It ends with the two devices found and
  the clock's steadiness. `build/GenBridge\ Clock/clockTest --loop` plays and listens (may ask for the microphone). Then Live on GenBridge Clock: GenBridge on Main to the card; and instead, GenBridge Monitor from
  GenBridge Clock Return to the card, with the metronome heard and no gaps; change Live's rate with the Monitor running; unplug the card while Live plays. So far only loaded by hand.

- [ ] **Order of preference, playing out (2027-01-02).** Docs/playing-out.md, "More than one device"; gbBridge notes §81. In Live: choose the card, then the headphones or speakers, and
  move the card Up. Unplug it while playing: the other takes over. Plug it back: nothing moves until Live stops, then the card plays. Save, reopen with and without the card. Checked so
  far only from `tools/vst3check --order`, with a made-up device over the Mac's speakers.
- [ ] **Dragging a row of the order of preference (2027-01-02).** gbDraw notes §32. Checked only in `tools/vst3host --drag`: in Live, drag one over another while playing, in the VST3 and the Audio Unit.
- [ ] **Forget on every device (2027-01-02).** gbBridge notes §81. Checked only in `tools/vst3host`: in Live, forget the one in use while playing (the next takes over), and the last one left (the mix goes to Live's own device); save and reopen.
- [ ] **Rate: only what the device has, and how it is resampled (2027-01-02).** gbDraw notes §33. On the QU-24 it should list 48000 alone, and say "resampled from 44100" with Live at 44.1 kHz, and "resampled only to match clocks" at 48.
- [ ] **The Trim bars (2027-01-02).** GenBridge and GenBridge Monitor: no snap near 0 dB; double-click goes to 0 dB; a drag can run past the ends. In Live, does a double-click on the plug-in's
  Trim still reach it, and is the drag recorded as automation?

- [ ] **Pass on to host, and the upright meter (2027-01-02).** gbParams notes §9, gbDraw notes §34. Playing out, Live's main meter moves; Off makes it stop, with no click at the
  card; the choice is saved with the set. The meter on the right agrees with Live's own on the same track (Trim at 0 dB), its readout resets on a click, and the window opens at its new width.
- [ ] **GenBridge Clock as one stereo pair (2027-01-02).** After reinstalling it, Live lists outputs 1 - 2 only; the 8-channel format in Audio MIDI Setup gives 8, and is kept after a restart.
