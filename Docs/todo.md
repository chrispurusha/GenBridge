GenBridge TODO

Things to do. ONE LINE PER ITEM - keep it that way.
Measurements, reasoning and completed-work narrative go in findings.md, NOT here.
Built-but-unchecked work goes in to-test.md.

Shared with the sibling projects

- Need a pre-trim for going into the plugin.
- Monitor insert: any Audio Unit effect since 2026-12-22 (gmInsert notes) - see to-test.md. Still open: VST3 hosting (app only); more than one plug-in in a row
- Option to show metering on all inputs on a device, to allow finding the in-use inputs as a stereo pair or mono.
- Application needs to build as an XCode project, for debugging.
- Align role BUILT 2026-10-09 (to-test): Extra Latency confirmed in Live by CT, now set automatically by an aligning instance on the recording track (gbAlign notes). Next: the instrument panel has no Extra row yet (generic parameters only)
- Need to be able to host multiple instances of this plugin on a DAW. Can we make sure we're OK on that? I've had the Kronos stop sending audio 'til I rebooted it, which happened after I added a track for TB03.
- I'm not sure we're defaulting to stereo audio connection? We should be, if not.
- Being able to select Host input for the instrument plugin, possibly makes no sense in hindsight? Can we see a use for that? Might make more sense for the effects plugin, even there, there might be no point.
- DONE 2026-09-09 for the three identical files (device, ring, stubs -> SynthLib/audio and SynthLib/plugin), and 2026-09-11 for the editor window: gbEditor.mm is gone, replaced by SynthLib's shared IPlugView and AU view; and the same day the panel view: gbView.m/msView.m (91% alike) became SynthLib/plugin/synthlibPanelView.m, driven by a per-project tSynthLibPanel in gbPlugin.c
- gbStatus and msStatus share the slot mechanism and differ only in the payload struct: worth one SynthLib slot allocator with a project-supplied payload rather than two

Features

- GUI overhaul (CT, 2026-12-22), plug-ins and Monitor: SynthLib's shaded buttons, dials and panels in place of the flat rows, laid out like the newer sibling plug-ins
- BUILT 2026-09-09, not yet played through a synth - see to-test.md. Live routes into the instrument's aux bus (logged from Live itself), the passthrough and the parameter are in, vst3check covers the audio path, and the open question is whether the measured figure should be reported in full or with the host's own input path taken off it. The shape, for reference: a new "Capture source: Device | Host input" PARAMETER at the end of the id list - NOT a "Host" entry in the device slots, because those are positions in the device list and renumbering them silently repoints saved automation; reconfigure() opens nothing in that mode; gb_bridge_render() branches to a passthrough with the trim applied; reported latency becomes the measured offset with no pipeline term; and the panel greys device, rate, buffer, first channel and mono/stereo, along with the ring, drift and underrun figures, which would be meaningless rather than zero
- GenBridge Monitor: BUILT 2026-10-08 (monitor/, ./do-monitor, in the release) - see to-test.md. Still open:
- Monitor: tighten the setpoint floor - its 2 x RESAMPLER_TAPS term (128 frames, 2.7 ms) is likely needed only after a resync, when the resampler has no history; prime it instead and test the shorter floor for dropouts (gmEngine notes §3)
- Monitor: one device in both roles still goes through the ring and resampler; a direct copy inside one callback would remove the bridge's ~5 ms for that case
- Monitor: the latency figure is from reported device latencies, not measured - a loopback measure (play a click out, find it back in) would show what a driver under-reports
- Option to filter out MIDI messages coming FROM the device, in case it is not purely in local-off mode - a synth whose own keyboard or sequencer still sends MIDI can echo notes back into the DAW (doubled notes, or a loop through GenBridge's MIDI out); filter by message type (notes, CCs, clock, transport) per device
- Run tools/vst3check with at least three audio inputs connected: with fewer, "device restored from the saved UID, not the default" is SKIPPED (it uses the third input). The run opens an input device for a few seconds

Bugs


- A fresh panel now reads Buffer 32 samples, the default GenBridge has always registered with hosts; the old gbEditor.mm panel hard-coded 64 and disagreed with it (2026-09-11). Decide which the default should be and make the registered value say it
- The device buffer size is stored per PROJECT, but it is arguably a property of the INTERFACE - the same value is wanted in every project on the machine, and a setting chosen but not saved is silently lost (findings 2026-09-08 (17), which cost an evening). Consider a machine-wide preference keyed by device UID, with the project state overriding it where present
- A device already open elsewhere silently keeps ITS buffer size, and GenBridge's request is accepted and ignored - the panel now says so, but nothing tries to recover. Worth deciding what should happen: re-request when the other holder lets go, or say plainly on the panel that the setting cannot take effect while something else has the device. See findings 2026-09-08 (10)
- GB_AUTO_MARGIN (1.25) has never been justified by measurement - it is 6.3 ms of headroom at a 1024 frame host buffer, on top of a floor that is already the worst case. Sweep it toward 1.05 against the underrun counter and see what it actually needs; and consider exposing the manual setpoint (targetMs), which is honoured today but has no control
- RING SEEN BACKING UP ABOVE ITS SETPOINT: fill climbing 1318 -> 2003 against a setpoint of 1440 on an Analog Rytm, drift wandering rather than settling. If that is real rather than a rig artefact it makes the honest pipeline delay genuinely larger than the setpoint implies, which is the reporting question from the other end. See findings 2026-09-08 (8)
- device_enumerate() silently stops at DEVICE_MAX (64) and the device parameter is normalised across that same constant, so raising it re-scales every saved project - see findings 2026-09-02
- FX output can't be recorded on its own Ableton audio track - attributes now cleared as the cause (see findings 2026-09-02), so the question is whether to document the routing workaround or build a virtual driver
- On Cubase, helix audio is playing when Kronox is selected. Says capturing Helix, but Kronos actually selected. Seems OK on Ableton as-is.
- Ideally should be able to freeze / bounce when we're using GenBridge as an instrument. Although, Elektron OverBridge doesn't do that, so not high priority.
- Only seen once. When dragging GenBridge onto Ableton session screen, audio track was created which didn't send to main.
- Locking-up if I select a QU24 input with a frame size less than 64 - shared-device guard, restore-on-close and the reconfigure debounce all landed 2026-09-02, so RETEST before chasing further
- Resampler: SynthLib's `audio/resampler.c` to merge with its `audio/synthlibResample.c` (SynthLib TODO)
- Undo and redo (owner 2026-12-14: every app and plug-in needs them): settings changed in the app and the plug-in, through SynthLib's shared stack when built (SynthLib `TODO.md`); G2Alike's `undo.c` is the model
