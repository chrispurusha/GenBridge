# gbClock.c notes

An AudioServerPlugIn: loaded by the Mac's sound service from /Library/Audio/Plug-Ins/HAL, in a process of its own, with no kernel extension. What it is for and how to use it: `Docs/playing-out.md`.

## 1. Two devices, one clock

One device with both directions is the usual loopback, and puts a DAW's output among its inputs. Here the clock has only outputs and its return only inputs. Both take their time from the same anchor: whichever
starts first sets it, the second joins. Neither can become the Mac's default device, as its sound would go nowhere.

## 2. Each place in the ring says which frame it holds

A plain ring is heard again and again once the DAW stops and somebody still listens. Each place is stamped with its frame number; a reader that finds another number there gives silence. Frame numbers only go
up, through restarts and changes of rate, so no number is ever used twice. The two devices run on different threads: the stamp is cleared, the samples written, the stamp set.

## 3. The return follows the clock's rate

Only the clock's rate can be set. A listener asking the return for 44.1 kHz would otherwise change the rate the DAW runs at; `device_is_running_somewhere()` on the return says nothing about the clock. A change
is asked for on both, as the sound service stops and restarts each for it, and each shows the new rate from its own turn on. The first of the two moves the clock.

## 4. What was left out

Steering the clock onto a real card's (tried in the prototype: within 0.4 of a frame after about 10 s). The correction it saves is some tens of parts per million, which nobody hears, and it needs a helper
running all the time.

## 5. One stereo pair, or 8 channels

A DAW lists and switches on a device's outputs as it likes, and nothing a driver says can untick them; so the clock has only one pair until the
8-channel format is chosen in Audio MIDI Setup (the owner, 2027-01-02). The choice is the clock's, its return follows, as with the rate (§3), and
each changes while the sound service has it stopped. It is kept in the sound service's own storage for drivers. The ring is always 8 wide: what a
narrower clock does not play is silence there, so the two devices can differ for the moment between their turns.
