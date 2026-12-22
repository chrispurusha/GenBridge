# gmInsert.c notes

The longer comments for `monitor/gmInsert.c` and `gmInsert.h`, numbered; the code points at each as `// notes §k`.

## 1. A plug-in in the monitor's path (2026-10-16, any effect since 2026-12-22)

CT: host a plug-in in the Monitor for live guitar monitoring - app only, an Audio Unit to begin with. It was Helix Native alone
until 2026-12-22; now the Plug-in row takes any installed Audio Unit effect (`aufx`, `aumf`), kept by its registration
(`tGmPlugin`), with its name only for showing one that is missing. Units that can only be made asynchronously are left out of
the list. Choosing one restarts the routing, as any routing change does: the unit is loaded in `open_engine()` before the devices
start, at the OUTPUT's rate, and unloaded in `release()` after they stop, so the audio thread never races it.
A unit that will not load leaves the monitor running dry, and the panel says so. It must take stereo in and out.

## 2. Processing (`gm_insert_process()`)

Stereo, 32-bit float, one buffer a channel, in place: after the resampler and before the trim and the output
mapping. A mono input is fed to both sides. The unit pulls its input through a render callback that copies from
the same buffers it renders into (skipped when an in-place unit hands back our own pointers). The latency it
reports is in the panel's figure (`gm_insert_latency()`), asked for each time, since a setting may change it.

## 3. Its settings (`save_state()`, `restore_state()`)

Remembered the way a DAW remembers a plug-in: the unit's ClassInfo (its whole state - the preset and all) is
written to a file of its own beside the Monitor's settings when the unit unloads, on Stop, a routing change
or quit, and handed back to it when it next loads. Checked offline: 94 KB written on close.

Each plug-in has its own file, `plugin-<type>-<subtype>-<maker>.plist` in hex, so going from one to another and back loses
nothing. Helix Native keeps `helix-native.plist`, the name from when it was the only one.

## 4. Its editor (`show_insert_editor()` in gmApp.m)

"Edit Plug-in" appears while the unit is loaded and opens the unit's own Cocoa view in a window. The window is
closed before the unit unloads (`gm_insert_on_close()`), since the view must not outlive what it draws.

A NEW VIEW ON EVERY OPEN (2026-10-17). The first version kept the window and its view when the user closed it,
and showed the same view again on the next Edit. CT then saw a blank Helix window, the plug-in still running and
sounding, until a restart: an editor view may stop drawing when its window closes and does not start again. Now
closing the window releases the view and the window (`GmInsertWindowDelegate`), and every Edit asks the unit's view
factory for a new one - what a DAW does.

A unit with no view of its own gets the system's generic one. The view sits in a plain holder view: a plug-in that changes its own size
makes the window follow (`editorResized:`), a window dragged larger makes the view follow, and with no holder between them
each set the other off without end. The window can be dragged larger only when the view says it can stretch.

## 5. A plug-in that takes the app down (`mark_loading()`, `gm_insert_settled()`)

A monitor left running starts by itself, so a plug-in that crashes on loading would crash every launch. `plugin-loading.txt` names
it from before it is loaded until the app's next half-second poll with it running. If the file is there at launch the plug-in is
left out, the settings are saved without it, and the panel says which it was. Choosing it again tries again.

## 6. The menu (`GmPluginMenu` in gmApp.m)

A native menu, not the panel's own: there can be hundreds, and it scrolls, has a submenu a maker and takes typing. Read afresh each
time it opens. It is opened after the click has been dealt with, since it runs its own loop until it closes.
