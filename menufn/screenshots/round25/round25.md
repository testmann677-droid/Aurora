# Aurora round 25

## Auto updater
- Kept as in round 24. Build number is now 25, so an installed round 24 finds aurora-round25.exe on aurora-latest and updates itself silently.
- Updater proof in CI: success replaces the exe and the new exe writes "Aurora Round 25 / build 25"; bad checksum and offline leave files unchanged.

## Fixed this round from the 80-agent swarm
- Save on change: toggle switches, all sliders, RAM bytes click, Rapid mode card, suspend hotkey capture, plus the shared switch and slider helpers (covers Settings, Crosshairs, Prefire, Drag Edit and Pickup).
- Hidden hooks: typing, popups, keybind capture and Wall capture no longer suspend hooks while the menu is hidden. Wall analyzer open no longer counts as a popup for the hook gate, so F1 to scan works while the analyzer is open. The Prefire sound chooser now counts as a popup.
- Suspend hotkey: conflict clear no longer erases the new Pause key.
- Home: Edit Style tile shows Paused with the menu pause; macro rows centred in the card.
- Pickup: removed the fake + Step / Remove control; the sequence is always one trigger and one tap.
- Edit Style: removed the hidden click zone on the status row.
- Auto Build: bind-use list no longer reads keybind slot -1.
- Wall Retake: bind change while holding releases the old held key; duplicate suspended checks removed (dead code).

## Still open (not finished this round)
- Crosshairs: right card still clips the last slider rows at 1024x720 and 900x680; scrollbar over style tiles.
- Wall Retake: keyboard Shoot bind and mouse Activation bind are still not called from the hooks; transition badges are still inert.
- Rapid Edit: Reset mode still reads the Rapid Edit bind in the card, chip, summary and popup; alt binds are unused.
- Auto Build: transition delay/branch still not honored by the hold engine; sequence chips stay read-only.
- Drag Edit: cycle hotkey still runs when Cycle is off; Edit Style toggle is drained only on the Edit Style page; base mode can be overwritten by cycle.
- Settings Window: Minimize action still behaves like Hide to tray.
- Settings Configs: profile name checks still fall back to "Profile"; bind-slot keys are not yet blocked on profile apply.
- Keybinds Hotkeys view: Sprint, Cycle and Wall analyzer slots are missing; active keys still use a green fill.
- Wall Analyzer: Scan again at the done stage is still a no-op; prompts still name F1 after a rebind.
- Layout polish items per tab remain listed in the swarm reports (spacing, insets, dead bands).

## Checks
- Self-test, hidden fire, updater E2E (success, bad checksum, offline), perf probe, standalone proof and fresh screenshots at 900x680, 1024x720 and 1280x760 run in CI on the Windows runner.
