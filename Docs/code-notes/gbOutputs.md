# gbOutputs.c, gbOutputs.h

The devices to play out of, in the owner's order of preference. No device is opened here and nothing is locked: `tools/outputsTest` checks
the rules on their own, `tools/vst3check --order NAME` the whole with a device that comes and goes.

## 1. The list

Most preferred first, connected or not. Only devices once chosen are in it, so a monitor plugged in does not take the sound. Choosing one puts
it above every other connected one; one that is away and preferred stays above it, and is taken again when it is back. With no room, the
least preferred goes.

## 2. Finding a device

By its UID, then by its name, as an interface may get a new UID in another socket. Once found by name the entry takes the new UID. A
device without outputs never counts.

## 3. As text

`uid<tab>name`, a line each, in the project (gbState notes §22) and in the preferences (`outputs`; on Linux `output1`...), where a new GenBridge
starts from. `GENBRIDGE_TEST` in the environment gives a test preferences of its own.
