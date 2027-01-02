# gbClockSetup.c

## 1. Where the clock comes from
`do-plugin` puts the folder `GenBridge Clock` (the device, its test and `setup`) in each bundle's `Resources`, so the menu works however the plug-in was
installed. The script is the release's own, `clock/setup`: it checks the device before installing it and takes it out again if macOS does not load it.

## 2. The password, and the answer
`osascript` runs the script with administrator privileges, so macOS asks for the password in its own window and GenBridge never sees it. It runs as a child
process on a thread of its own: done on the host's main thread it would freeze the DAW for the ten seconds or so that it takes. The script's last line is what
the user is told; a line after it carries how it ended. No such line means that macOS refused, or that the user cancelled (-128).

## 3. Kept loaded
The worker may outlast the plug-in instance, and a host may unload the bundle when the last one goes. The bundle is opened once more and never closed.
