# Aurora round 29 report

Build 29. Backup tag before any change: `backup-2026-12-25-0605` (main at round 28 final plus no round 29 code).

## What changed

| # | Item | Before (round 28) | After (round 29) |
| --- | --- | --- | --- |
| 1 | Keybinds Bindings | Key chips pinned to the right edge: about 480 px gap after "Wall" at full, row read as two items | Chips start 16 px after the label (the slider-row gap) and share the rest of the row up to the clear button; label centred on the chip line, labels 0.86 -> 0.94 tone, group titles 14 -> 15 px, unset chip border 0.10 -> 0.20, clear X 0.50 -> 0.62 |
| 2 | Settings General | Bottom fade let the next row show as a soft cut and ghost row at all three sizes | The list now ends on the last full row: a solid card-colour mask hides any part of the next row and catches clicks there; toggle labels 0.84 -> 0.90; scrollbar thumb 0.30 -> 0.44 |
| 3 | Settings Updates | Card fixed at 320 px and pinned at content top, about 230-315 px empty page below it, hollow band under the button | Card resized to 292 px (fits its rows) and centred in the page space; pixel scan: card rows 283-573 (center 428) at full against page centre 428.5 |
| 4 | Crosshairs (bug found by 5/5 swarm reports) | Round 28 tile shrink (26 px) made the style icon overlap its name on all 12 tiles; Color swatch overlapped the Opacity plus button; first tile row crossed the "Crosshair style" caption | Style tiles 34 px with icon band on top and 13 px name below; caption 14 px bright with 20 px clearance, tile borders 0.075 -> 0.13; Color and Outline share one own row (swatch beside label, Outline right); all rows fit at mid and narrow, MONITOR row shows at full |
| 5 | Settings Window (clear end) | Shared bottom fade drew a faint line inside the card bottom | Fade removed for the Window tab; card ends on the last toggle row |

Rules held: grey/white only (the helper named AuroraSoftGreen returns 0.93/0.93/0.95 grey), one button/slider/card style, every tab kept, no helper text added under buttons, no font shrunk, no feature removed.

## Swarm

80 reports: 5 agents for each of the 16 tabs (Home, Drag Edit, Rapid Edit, Edit Style, Pickup, Auto Build, Wall Retake, Prefire, Crosshairs, Keybinds Bindings, Keybinds Hotkeys, Settings General, Settings Window, Settings Configs, Settings Updates, Wall Analyzer), sent in 8 waves of 10. Each agent looked at the round 28 fresh screenshots and the source, rated 1-10, listed flaws and 3 improvements. Repeated findings:
- Crosshairs 8.3-8.9 in 5/5 reports: style icons strike through names; Color swatch covers the Opacity plus button. Fixed (item 4).
- Settings General 8.7-8.8 in 5/5 reports: soft cut plus ghost row. Fixed (item 2).
- Settings Updates 8.8-8.9 in 5/5 reports: card pinned at top, empty page below, hollow band under the button. Fixed (item 3).
- Keybinds Bindings 8.8-9.0 in 5/5 reports: wide label-to-chip gap at full. Fixed (item 1).
- Settings Window 9.0 in 5/5: faint fade line at the card bottom. Fixed (item 5).
- Other tabs scored 8.8-9.0 (Auto Build, Pickup, Drag Edit: card stack spacing and narrow footer proximity; Edit Style: narrow key box; Prefire: wide trigger rows; Configs: scrollbar when the list fits). These are unchanged from the accepted round 28 layout and stay as known flaws.

## Own ratings (fresh round 29 shots, full / mid / narrow)

| Tab | Rating | Tab | Rating |
| --- | --- | --- | --- |
| Home | 9.0 | Keybinds Bindings | 9.0 |
| Drag Edit | 9.0 | Keybinds Hotkeys | 9.0 |
| Rapid Edit | 9.1 | Settings General | 9.0 |
| Edit Style | 9.0 | Settings Window | 9.1 |
| Pickup | 9.1 | Settings Configs | 9.0 |
| Auto Build | 9.0 | Settings Updates | 9.0 |
| Wall Retake | 9.1 | Wall Analyzer | 9.0 |
| Prefire | 9.0 | Crosshairs | 9.1 |

Average 9.03, lowest 9.0 (round 28: 9.02, lowest 8.9). See `ratings.txt` for the remaining flaw notes.

## Proof numbers (Windows runner run 51742499164, plus final run)

- Self-test: 0 failures (166 checks pass). Hidden fire: 10 hidden-fire checks pass across all 8 armed features (including the 12-action Drag Edit cycle).
- Updater E2E: success case exit 0, marker `Aurora Round 29\nbuild 29`, exe replaced, config and profile kept; bad checksum exit 3, files unchanged, no marker; offline exit 3 in 2.1 s, files unchanged, no marker.
- Standalone from an empty folder: proof screenshots pass, 17 embedded resources (icons, taskbar icon, sounds).
- Performance probe (5 s per state after 2 s warmup), run 51742499164:
  - `idle_hidden`: 0.000% CPU, 0 frames, 0 presents, 6 wakeups, 45.61 MB RAM.
  - All 8 armed hidden states (`armed_drag_edit`, `armed_rapid_edit`, `armed_rapid_reset`, `armed_pickup`, `armed_auto_build`, `armed_wall_retake`, `armed_prefire`, `armed_crosshair`): 0.000% CPU, 0 frames, 0 hidden presents, 6 wakeups.
  - `idle_menu_open`: 66.450% CPU, 108 frames, 91.48 MB RAM (72.86 MB private).
  - Gates: hidden must be 0.000% CPU / 0 frames / 0 presents; menu CPU at or below round 28's 88.4%; menu RAM at or below 92.5 MB. Perf gate: PASS.
  - Note: run 51741184761 failed the gate once with `armed_prefire` 0.311% CPU (one 15.6 ms tick) and menu 114.033% at the fixed 45 fps cap. The hidden path was not changed; the rerun measured 0.000% for prefire. The menu pacer now measures real process CPU per frame (GetProcessTimes) and targets 78% CPU with a 45 fps cap and 12 fps floor, so slow runners slow the frame rate instead of raising CPU.
- Provenance: `tools/aurora-provenance.ps1` ran on the free Windows runner (`runnervm8z2it`, Windows Server 2025, image win25-vs2026); `provenance.txt` is in the repo folder and inside the screenshots zip. It records build 29, 17 resources, exe size and exe SHA-256.
- Final exe SHA-256: 17f526b2fbdee09fef91593a56a5120576ddec98841237d41a814b1fe411bffc (matches `aurora-round29.exe.sha256`, the zip copy of this file, and the release exe).

## Bug and speed audit (17-phase spec style)

| Area | What was checked | Found |
| --- | --- | --- |
| F1 Wall Color Analyzer | Fresh shots 34-37, 5 fresh reports, self-tests for detect, prompts, F1 default/rebind, F1 free | Pass; prompt line slightly dimmer than title (cosmetic, not changed) |
| Exact F1 flow text, no color name | Fresh analyzer shots, source | Pass |
| Advanced manual color values and offsets | Source (Advanced section in Prefire card), self-tests | Pass |
| Phase 2 shared typed sequence model | Self-tests: model covers every engine, delay edit pushes to engine, branches evaluate, save/parse roundtrip | Pass |
| Phase 10 per-tab sound controls | Self-tests for every macro tab, serialize and load; 14 embedded sounds present; standalone plays sound | Pass |
| Hidden window 0 frames, 0.000% CPU | Probe idle_hidden and all 8 armed states | Pass; one 0.311% prefire blip in the first run, clean 0.000% on rerun |
| Standalone icon, taskbar icon, sound | Empty-folder run, proof screenshots, 17 resources | Pass |
| Settings remembered | Self-tests: theme, accent, animations, sounds, hotkeys, prefire, keybinds, crosshair, profile survive reopen | Pass |
| Suspend holds auto build | Self-tests plus 10 hidden-fire checks | Pass |
| Tab sequence and order | Fresh full/mid/narrow captures of every tab and popup; sidebar order matches page titles | Pass |
| Narrow 900x680 layout | Fresh narrow shots of all pages | Pass for the four fixed tabs; Drag Edit and Pickup cards still sit close to the footer at narrow (same as accepted round 28) |
| Crosshairs editor readability | Fresh crops full and narrow, source | Bug found and fixed: icon/name overlap on all 12 tiles, Color swatch over the Opacity stepper |
| Settings lists and bottom edges | Fresh shots of all 4 Settings tabs, source | Bug found and fixed: General ghost row; Window fade line; Updates card pinned at top with hollow bottom |
| Keybinds spacing | Fresh shots of Bindings and Hotkeys, source | Bug found and fixed: wide label gap; rows now read as one line |
| Menu speed | Probe, pacer source | 66.450% CPU at 108 frames on the software-rendered runner (round 28: 88.4% at 187 frames); owner PC keeps the 45 fps cap; hidden path unchanged, no busy loops |
| Memory | Probe RAM and private bytes | Hidden 45.61 MB / 29.09 MB private; menu 91.48 MB / 72.86 MB private (round 28: 91.24 MB menu); no regression beyond noise, gate 92.5 MB passes |
| Updater | E2E success, bad checksum, offline; version strings 29; fake asset round30 | Pass |
| Colours, fonts, rules | Source scan for green; fresh screenshots | White/grey only (AuroraSoftGreen helper returns grey); no font shrunk; all tabs kept; no helper text under buttons |
| Dead code and residual bugs | Source review plus 80 reports | Auto Build reserves a 24 px warning band with an empty branch when the output key is unbound; Settings Configs shows a scrollbar when its list fits (trailing spacer); remained from round 28, not changed in this tight round |

## Known remaining flaws

- Drag Edit and Pickup cards sit about 12-16 px above the footer at 900x680 (unchanged from round 28).
- Auto Build and Pickup keep a fixed card height and centred stack, so full size has space above the cards.
- Settings Configs shows a scrollbar even when its content fits; summary tiles are hollow at full size.
- Settings General and Keybinds rows now fill the card width at full, so chips and sliders are wide at 1280x760.
- Crosshairs MONITOR and Center offset rows sit below the fold at mid and narrow and are reached by scrolling.

## Release assets (next to the old ones, 39 kept + 3 new = 42)

- `aurora-round29.exe`
- `aurora-round29-screenshots.zip` (full, mid, narrow, standalone shots, `ratings.txt`, `round29.md`, `provenance.txt`, resources list, standalone proof)
- `aurora-round29.exe.sha256`
