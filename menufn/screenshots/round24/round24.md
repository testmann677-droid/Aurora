# Aurora round 24

## Silent auto updater
- One check at startup on a worker thread against the public release aurora-latest. The UI never waits on the network.
- When a newer aurora-roundNN.exe asset exists, the menu top turns red and shows "New version available". After 1.8 s on a visible window the update downloads, the SHA-256 from the release is checked, the file is checked for a valid program header, and the running exe is replaced in the same folder. Aurora then starts the new build and removes the .old backup on the next start.
- Settings has a new Updates section: current version (Round 24), latest version, status and a "Check for updates" button.
- Safe failure: no network, GitHub down, checksum mismatch, invalid file, or a folder that refuses a write all leave the current build running and untouched.
- Autosave, settings and profiles live beside the exe (aurora_config.ini and profiles/) and the replace script never touches them.
- The check costs nothing while the window is hidden: the download waits until the menu is visible. Hidden idle measured 0 frames and 0.000% CPU.
- No external asset files are used: icon, sounds and fonts are embedded in the exe.

## Fixes from the 80 reviewer pass
- Hotkeys: the Suspend (Pause), Prefire overlay and Wall analyzer keys are registered at startup, so they work before the first capture ends. Conflicts clear all owners.
- Auto Build key in the Hotkeys view now drives the real trigger instead of a dead copy.
- Rapid Reset uses its own trigger slot.
- Persisted to config: Drag Edit prefix slot, Edit Style mode, weapon types, Home temperature sensor, suspend and overlay hotkeys.
- Typing in any field or popup, and the Wall analyzer key capture, pause the hooks so letters like V or I never fire macros.
- Pickup delay cannot reach zero (no spin); holding a wall-charge macro stops on suspend.
- Profile share codes hold up to 8192 characters.
- Removed hidden click boxes at the old top status row on Drag Edit, Rapid Edit, Prefire and Crosshairs; the top right key chip is the one control.
- Layout: Drag Edit sequence chain fits at 900 px; Home tiles capped at 104 px; Wall Retake tiles at 140 px; Pickup chips at 144 px; Edit Style chip at 96 px; Auto Build output spans the full card.
- Updater messages are short and fit the row.

## Checks
- Self-test: 0 failures (177 PASS lines), in the repo exe and in a standalone empty-folder run.
- Auto updater end-to-end (CI): success case replaced the exe and the new exe wrote "Aurora Round 24 / build 24"; config and profile stayed intact. Bad checksum: exit 3, files unchanged. Offline: exit 3 in 2.1 s, files unchanged.
- Hidden fire tests: Drag Edit, Rapid Edit, Rapid Reset, Pickup, Auto Build, Wall Retake, Prefire, Crosshair all PASS while hidden.
- Hidden idle: 0 frames rendered, 0 presents, 0.000% CPU, 39.8 MB RAM.
- Hidden armed states (all 8 macros + Crosshair): 0 frames, 0.000% CPU, 39.7 to 53.6 MB RAM.
- Prefire HUD path while hidden (armed_prefire): 0.000% CPU, 0 frames; the overlay draws only when shown.
- Menu open for 5 s: 108% CPU (3 vCPU runner), 305 frames, 91.6 MB RAM.
- Standalone empty-folder proof passed; resources listed (icon atlas, app icon, sounds).

## Ratings
Average 8.84 across 16 units (minimum 8.70). Home 8.9, Drag Edit 8.8, Rapid Edit 8.9, Edit Style 8.8, Pickup 8.8, Auto Build 8.9, Wall Retake 8.8, Prefire 8.8, Crosshairs 9.0, Keybinds 8.8, Hotkeys 8.8, Settings General 8.9, Window 9.0, Configs 8.9, Updates 8.8, Popups 8.8.

## Next polish (3 items per area, short)
- Home: top-right key chip spacing; summary tile text alignment; sensor pill width.
- Drag Edit: Hotkeys card height at narrow width; mode row spacing; sequence hint text size.
- Rapid Edit: Summary card row gaps; sequence tiles height at full width; card border contrast.
- Edit Style: sequence card empty height at narrow width; chip height; style tile hover contrast.
- Pickup: timing tiles spacing at narrow width; trigger row hint alignment; step chip width.
- Auto Build: helper text tone; transition row spacing; output chip width at full.
- Wall Retake: card height at full width; transition badge width; activation row padding.
- Prefire: scan rate row spacing; preview map outline; floating status chip width.
- Crosshairs: preview tile borders; style tile padding; bottom row alignment.
- Keybinds: key gap at narrow width; active key fill; label tone.
- Settings: empty space below short sections (General, Updates); search field padding; toggle column alignment.
- Popups: footer button widths; title spacing; scrim tone.
