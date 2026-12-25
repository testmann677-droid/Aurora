# Aurora round 26

## What changed (before -> after)
- Hidden CPU (armed_rapid_edit): 0.310% -> 0.000%. Cause: the hidden loop woke every 500 ms and ran all per-frame ticks, so Windows sometimes billed one 15.6 ms CPU tick (0.31% of 5 s). Fix: hidden/minimized windows now run only the overlay ticks (crosshair, prefire overlay, wall analyzer) and wait 1000 ms. Hidden loop wakeups: 11 -> 6 per 5 s.
- Crosshairs right card: style tiles 50 -> 44 px, slider row pitch 50 -> 38 px. Mid and narrow now show every slider (Thickness through Dot size) with no scrollbar over the tiles. At full size the last slider ("Corner roundness") is still cut by the card bottom (open).
- Wall Retake: keyboard Shoot bind now reaches the engine (was mouse-only); mouse Activation bind now reaches the toggle (was keyboard-only).
- Wall Retake and Auto Build transition badges: they were editable but the hold engines never read delay/branch. They are now display-only arrows; no dead control. The engines keep firing on game input timing.
- Rapid Edit: Reset mode now shows the Rapid Reset binds (card, chips, summary, popup) instead of the Rapid Edit bind. The second Building Edit bind (alt) now triggers Rapid Edit.
- Auto Build: Output helper line removed, missing-key highlight works, Sequence card heading readable; transition controls are display-only.
- Drag Edit: Cycle hotkey does nothing while Cycle is off. Edit Style hotkey now applies from any page (handled in the main loop, not only on its page).
- Settings Window: Close -> Minimize now minimizes to the taskbar (was hide to tray). Minimize button respects "Hide from taskbar".
- Settings Configs: symbol-only names are rejected (no more silent "Profile"); bind-slot keys (dragPrefixSlot, rapidEditSlot, rapidSelectSlot, rapidResetEditSlot, rapidResetSelectSlot, autoBuildSlot, wallBuildSlot, wallWallSlot) are blocked on profile apply.
- Keybinds Hotkeys view: added Drag Edit: Sprint mode, Drag Edit: Cycle count, Wall Analyzer: Scan; "Crosshair: Next preset" renamed "Crosshair: Overlay"; active keys use white/grey fill (no green).
- Wall Analyzer: "Scan again" at the done stage restarts the scan; prompts show the current analyzer hotkey name instead of F1.
- Pickup: delay now shows real ms (2.0 ms slider, Timing 2.0 ms; was 20.0 vs 2.0); helper line removed.
- Updater: round 26 build number 26, version "Round 26". Updater finds round 26 with no external files (E2E success marker 'Aurora Round 26 build 26').
- Prefire sound chooser helper line removed.
- Min/max CPU: no change to HUD path (armed_prefire hidden = 0.000%).

## Proof (GitHub Actions run 51721619030, windows-latest, free runner)
- Self-test: 0 failures (main exe and standalone exe in an empty folder).
- hidden_fire: Drag Edit, Rapid Edit, Rapid Reset, Pickup, Auto Build, Wall Retake, Prefire, Crosshair: all PASS.
- editkey_output: all 8 features PASS (Rapid Edit 2 actions, Rapid Reset 3 actions).
- Updater E2E: success exit=0 marker='Aurora Round 26\nbuild 26' replaced=True config=True profile=True; bad checksum exit=3 unchanged=True marker_absent=True; offline exit=3 elapsed=2.1s unchanged=True marker_absent=True.
- Perf probe, 5 s each, hidden: idle 0.000% CPU / 0 frames; armed_drag_edit, armed_rapid_edit, armed_rapid_reset, armed_pickup, armed_auto_build, armed_wall_retake, armed_prefire, armed_crosshair: all 0.000% CPU, 0 frames, 0 presents, 6 hidden wakeups. Perf gate PASS.
- Menu open: 72.3% CPU, 260 frames (visible rendering, unchanged by design).
- Standalone proof screenshots from an empty folder: proof-out/standalone-proof-1..3.png.

## Ratings from fresh round 26 screenshots (see ratings.txt)
Average 8.69 (goal 8.9 not reached this round). Lowest: Settings Configs 8.5, Edit Style / Auto Build / Wall Retake / Updates 8.6. Main open items: tall stat tiles and short top row in Settings Configs, large empty Updates card, small Building edit chip vs huge Sequence card in Edit Style, large Sequence chips at full size in Auto Build, tall tiles in Wall Retake, last slider clipped at full size in Crosshairs, accent swatch row cut at the bottom in Settings General, dead band under the keyboard at full size in Hotkeys.

## Assets (tag aurora-latest, all older round 16-25 assets kept)
- aurora-round26.exe (sha256 8b6e4ae6ffa12591360cd74b0c42476ae2831a97f5da09cb7bb2b5811f7dfb47)
- aurora-round26-screenshots.zip
- aurora-round26.exe.sha256
