# gmSettings.c notes

## 1. the file

`~/Library/Application Support/GenBridge Monitor/settings.txt`, one key=value a line. Devices are stored by
UID, not name or position, so the same interface is found again whatever else is plugged in. Unknown keys
are skipped, so an older build reads a newer file.

## 2. `helix=`

Until 2026-12-22 the file had `helix=0` or `1`. `plugin=` replaces it: type, subtype and maker in hex, then the name. A file with
`helix=1` and no `plugin=` still opens with Helix Native.
