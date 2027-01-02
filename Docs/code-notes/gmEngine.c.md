# gmEngine.c notes

The longer comments for `monitor/gmEngine.c` and `gmEngine.h`, numbered; the code points at each as `// notes §k`.

## 1. `gm_engine_poll()` (gmEngine.h)

Device arrivals and departures come from CoreAudio on its own thread (`device_watch_list()`), which only
sets a flag. The app's half-second timer calls this on the main thread, which is where opening and closing
devices belongs. A running monitor whose input or output disappears drops to "waiting"; a waiting one opens
again as soon as both are present, so unplugging and replugging the Helix needs no click.

## 2. file scope

GenBridge Monitor (2026-10-08, CT): route one input pair - or one channel - of one device to an output pair
of another, with as little delay as two independent clocks allow. The use it was built for: play guitar
through a Line 6 Helix and hear it on the QU-24 (Helix USB 1/2 -> QU-24 USB returns 29/30) while GenBridge,
in the DAW, records the Helix's unprocessed channel.

It is the proof of concept's bridge (poc/genbridge.c) made into an app: SynthLib's ring between the two
devices' callbacks, the windowed-sinc resampler on the output side and the drift loop steering its ratio so
the ring holds a fixed depth for ever. Two devices are two crystals; without the loop the ring would empty or
overflow within minutes. The same device in both roles also works - ratio 1, no drift - but goes through the
same path; a direct copy inside one callback would save the ring's few milliseconds (todo).

## 3. the setpoint (`open_engine()`)

The floor is the proof of concept's: one output block's worth of input, plus a whole input block (the fill
sawtooths by that much from block granularity alone), plus 1.5 ms for late callbacks (2 x RESAMPLER_TAPS until 2027-01-02, 2.7 ms at 48 kHz; captureBridge notes §43). x1.25
on top is GenBridge's margin (GB_AUTO_MARGIN), and the Safety row adds milliseconds beyond that. At 32-sample
buffers that is 240 frames, 5 ms, and 2.5 minutes Helix -> QU-24 ran with no dropout. With 1.5 ms it is
about 170 frames, 3.6 ms; not yet run as long.

## 4. buffer sizes (`claim_buffer()`, `release()`)

A device's buffer size is global to the device. If another client already has it running - the DAW with
GenBridge on the same Helix - changing it would change it under them, so it is left alone and the panel says
so (GenBridge findings 2026-09-08 (10), the same rule). Otherwise the requested size is clamped to the
device's range and set, and the old size is put back when the monitor stops or quits - but only if nothing
else is running the device by then (2026-10-08). A client that opened it after us, GenBridge recording the
Helix in Live, is running at our size, and restoring would change it under them. One device in both roles is
claimed once.

## 5. meters (`hold_peak()`, `gm_engine_status()`)

The callbacks keep the largest peak since it was last read; each status read takes it and zeroes it, so the
meter shows one frame's worth of peak at the panel's repaint rate. A load-and-store rather than an atomic
maximum: a lost update is one meter frame, not worth a compare-exchange loop on the audio thread.

## 6. channel mapping (`output_callback()`)

The ring carries the input's own width. Mono in to stereo out puts the channel on both sides; stereo in to
mono out sums at half each; otherwise straight through. The trim multiplies after the resampler, read once
per block, so moving it never reopens anything.

## 7. the latency figure (`open_engine()`)

What the devices report (each one's latency and safety offset, `device_latency_frames()`) plus one buffer at
each end, plus the bridge: the setpoint and the resampler's group delay. It is an estimate from reported
figures, not a measurement - a driver that under-reports shows a figure that is too good. The panel splits it
into "devices" and "bridge", because only the bridge part is the app's to reduce.

## 8. the input's rate (`claim_rate()`, the Rate row)

CT (2026-10-16): "Should be able to set input sample rate unless we're sharing". The Rate row asks for one of
44.1, 48, 88.2 or 96 kHz, or "As the device is" - the default, and what every setting file from before has. It
follows the buffer's rule (§4) exactly: set only when no other client is running the input device, through
`device_set_sample_rate_and_wait()` since a nominal rate change is asynchronous, and put back on stop only if
nothing else has started it since. A device that refuses the rate stays where it was; the stats line shows the
rate actually in force either way. The output is not given a row: it is usually the mixer or interface the DAW
also plays through, which is exactly the device whose rate must not move.

## 9. the input trim (`inTrim`)

CT (2026-10-16): a trim BEFORE the plug-in, to set the level Helix Native sees - the existing trim comes after it
and sets only what reaches the output. Same scale as the output trim (poc/trim.h), saved as `intrim=`, applied
live. With Helix Native in the path it scales what is handed to it; without, there is nothing between the two
trims, so it simply multiplies into the output gain. The In meter shows the device's level before either trim.

## 10. a rate that moves while it runs (`rate_moved()`, 2027-01-02)

A device's rate can be changed by whoever else uses it, and GenBridge Clock Return's changes with the DAW's. The ratio was set when the devices were opened, so the sound broke up until Stop and Start. Looked at
every two seconds; the devices are opened again at what they now have. An input's old rate is then no longer put back on Stop: the new one is somebody else's choice.

## 11. GenBridge Clock to itself (2027-01-02)

Its return as the input and the clock as the output is a loop that grows until it howls. Refused, with the words on the panel.
