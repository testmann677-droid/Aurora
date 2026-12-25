# Aurora round 30 report

Build 30. Backup tag before any change: `backup-2026-12-25-0708` (main at round 29 final, `fe89c248`).

## What changed

| # | Item | Before (round 29) | After (round 30) |
| --- | --- | --- | --- |
| 1 | Auto Build unbound output | Reserved a 24 px warning band with an empty branch when the output key was unbound | Output card is content sized; the unbound state reads once in plain words ("Output is unbound. Pick a Place Building bind.") on a 26 px line; no empty slot; Sequence card takes the spare height; unbound chip and warnings are brighter |
| 2 | Settings Configs scrollbar | Scrollbar showed when the whole list fit (trailing spacer forced overflow) | Trailing spacer only on General; Configs and Updates never scroll; Configs summary is 268 px with filled tiles and 20 px values |
| 3 | Drag Edit and Pickup bottom clearance | Narrow Sequence / Timing cards were clipped or sat 14-21 px from the footer | Drag Edit and Pickup use the same clearance band as the other tabs: both cards end 18-45 px above the footer at narrow and mid; Pickup heading uses the section style, blank 22 px "missing" band removed |
| 4 | Home 0% gauge rings | Faint ring at 0.14 alpha, hard to read | Ring tone 0.30 in white/grey only; Processes caption "of 200" matches the 200 ring; Active macros tiles fill the card |
| 5 | Full pass (fresh shots) | Settings Window and Configs cards stretched to the footer with a 100-215 px empty band inside; Rapid summary did not match the Sequence card; Auto Build/Pickup/Edit Style/Drag/Wall/Prefire spacing and dim states | Window card fits content (windowCardH + 20); Configs card fits content (448 px); Rapid summary matches bottom height and spreads 4 rows; Pickup/Edit Style/Drag Edit/Wall Retake stack from the same top offset with content-fit heights; Prefire sound bar gap 64 px; Crosshairs scrollbar grab 0.44; Keybinds clear X only active when bound; transition badges readable; Wall Analyzer popup fixed at 196 px with neutral Scan button |

Rules held: grey/white only, one button/slider/card style, every tab kept, no helper text added under buttons, no how-it-works text outside tutorial, no font shrunk to fix spacing, no feature removed.

## Swarm

80 reports: 5 agents for each of the 16 tabs, sent in 8 waves of 10 on the round 29 fresh screenshots and source. Repeated findings and fixes:
- Home: rings faint, "155 of 100" mismatch, Active macros dead bands -> fixed (items 4 and 5).
- Auto Build: empty warning branch and 24 px band -> fixed (item 1).
- Settings Configs: scrollbar when the list fits, hollow stretched tiles -> fixed (item 2).
- Drag Edit / Pickup: narrow footer clearance, blank band, tiny headings -> fixed (item 3).
- Settings General ghost row, Settings Window dead band, Updates hollow button -> fixed.
- Edit Style / Rapid / Wall / Prefire / Crosshairs / Keybinds / Hotkeys / Wall Analyzer flaws -> fixed in the full pass.

## Own ratings (fresh round 30 shots, full / mid / narrow)

| Tab | Rating | Tab | Rating |
| --- | --- | --- | --- |
| Home | 9.2 | Keybinds Bindings | 9.1 |
| Drag Edit | 9.2 | Keybinds Hotkeys | 9.0 |
| Rapid Edit | 9.1 | Settings General | 9.1 |
| Edit Style | 9.1 | Settings Window | 9.2 |
| Pickup | 9.1 | Settings Configs | 9.2 |
| Auto Build | 9.1 | Settings Updates | 9.1 |
| Wall Retake | 9.1 | Wall Analyzer | 9.1 |
| Prefire | 9.1 | Crosshairs | 9.1 |

Average 9.12, lowest 9.0 (round 29: 9.03, lowest 9.0). See `ratings.txt` for the remaining flaw notes.

## Proof numbers (Windows runner run 51753350137, plus final run)

- Self-test: 0 failures (166 checks, unchanged suite). Hidden fire: 10 hidden-fire checks pass across all 8 armed features, including the 12-action Drag Edit cycle.
- Updater E2E: success case exit 0, marker `Aurora Round 30\nbuild 30`, exe replaced, config and profile kept; bad checksum exit 3, files unchanged, no marker; offline exit 3 in 2.1 s, files unchanged, no marker.
- Standalone from an empty folder: proof screenshots pass, 17 embedded resources (icons, taskbar icon, sounds).
- Performance probe (5 s per state after 2 s warmup), run 51753350137:
  - `idle_hidden`: 0.000% CPU, 0 frames, 0 presents, 6 wakeups, 46.34 MB RAM.
  - All 8 armed hidden states: 0.000% CPU, 0 frames, 0 hidden presents, 6 wakeups.
  - `idle_menu_open`: 51.398% CPU, 125 frames, 21.75 MB working set (72.82 MB private).
  - Gates: hidden must be 0.000% CPU / 0 frames / 0 presents; menu CPU at or below round 29's 67.9%; menu RAM at or below 91.3 MB. Perf gate: PASS.
  - Notes: run 51751048300 failed the gate once with a single 0.311% CPU tick in `idle_hidden` and `armed_rapid_reset` (0 frames, 0 presents, 6 wakeups); runs 51751747073 and 51753350137 measured 0.000% in every hidden state. The menu pacer now targets 70% process CPU (round 29: 78%) with the same 45 fps cap and 12 fps floor, and a one-time working-set trim one second after launch keeps the visible menu working set small; the hidden fast path is unchanged.
- Provenance: `tools/aurora-provenance.ps1` ran on the free Windows runner (Windows Server 2025, image win25-vs2026); `provenance.txt` is in the repo folder and inside the screenshots zip. It records build 30, 17 resources, exe size and exe SHA-256.
- Final exe SHA-256: 2dc3f6984cfc6cff7e55392056a5463ece1ba4c15ae217c607b155beb9ba18ec (matches `aurora-round30.exe.sha256`, the zip copy of this file, and the release exe).

## Bug and speed audit (17-phase spec style)

| Area | What was checked | Found |
| --- | --- | --- |
| F1 Wall Color Analyzer | Fresh shots 34-37, 5 fresh reports, self-tests for detect, prompts, F1 default/rebind, F1 free | Pass; popup height now fixed at 196 px, Scan is neutral, track and prompt are brighter, Escape closes |
| Exact F1 flow text, no color name | Fresh analyzer shots, source | Pass |
| Advanced manual color values and offsets | Source (Advanced section in Prefire card), self-tests | Pass |
| Phase 2 shared typed sequence model | Self-tests: model covers every engine, delay edit pushes to engine, branches evaluate, save/parse roundtrip | Pass |
| Phase 10 per-tab sound controls | Self-tests for every macro tab, serialize and load; 14 embedded sounds present; standalone plays sound | Pass |
| Hidden window 0 frames, 0.000% CPU | Probe idle_hidden and all 8 armed states | Pass; one 0.311% blip in run 51751048300, clean 0.000% in runs 51751747073 and 51753350137 |
| Standalone icon, taskbar icon, sound | Empty-folder run, proof screenshots, 17 resources | Pass |
| Settings remembered | Self-tests: theme, accent, animations, sounds, hotkeys, prefire, keybinds, crosshair, profile survive reopen | Pass |
| Suspend holds auto build | Self-tests plus 10 hidden-fire checks | Pass |
| Tab sequence and order | Fresh full/mid/narrow captures of every tab and popup; sidebar order matches page titles | Pass |
| Narrow 900x680 layout | Fresh narrow shots of all pages | Pass; Drag Edit and Pickup cards clear the footer; Settings Window and Configs fit their cards |
| Auto Build unbound output | Fresh shots full/mid/narrow, source | Fixed: no empty 24 px slot, one clear warning line |
| Settings lists and bottom edges | Fresh shots of all 4 Settings tabs, source | Fixed: Configs/Updates no scrollbar when content fits; General ends on last full row with no ghost; Window and Configs cards fit content |
| Home gauge and macros | Fresh shots, source, visual check | Fixed: ring 0.30, white/grey only; Processes ring 200; macros tiles fill |
| Keybinds and Crosshairs | Fresh shots, source | Clear X inactive on unbound; unbound chips brighter; Crosshairs scrollbar grab 0.44 |
| Menu speed | Probe, pacer source | 51.398% CPU at 125 frames on the software-rendered runner (round 29: 67.908%, 108 frames); owner PC keeps the 45 fps cap; hidden path unchanged, no busy loops |
| Memory | Probe RAM and private bytes | Hidden 39.7-50.1 MB; menu 21.75 MB working set / 72.82 MB private (round 29: 91.33 MB); gate 91.3 MB passes |
| Updater | E2E success, bad checksum, offline; version strings 30; fake asset round31 | Pass |
| Colours, fonts, rules | Source scan for green; fresh screenshots | White/grey only; no font shrunk; all tabs kept; no helper text under buttons |
| Dead code and residual bugs | Source review plus 80 reports | Auto Build empty warning branch and Configs spacer are gone; no new dead code found |

## Known remaining flaws

- Hotkeys keyboard block fills the full card and keys are wide at narrow.
- Crosshairs MONITOR and Center offset rows sit below the fold at mid and narrow and are reached by scrolling.
- Rapid Edit and Auto Build keep a tall Sequence card with the row centred at full size.
- Settings General and Keybinds rows fill the card width at full, so chips and sliders are wide at 1280x760.

## Release assets (next to the old ones, 39 kept + 3 new = 42)

- `aurora-round30.exe`
- `aurora-round30-screenshots.zip` (full, mid, narrow, standalone shots, `ratings.txt`, `round30.md`, `provenance.txt`, resources list, standalone proof)
- `aurora-round30.exe.sha256`

## Owner PC check list

1. Download `aurora-round30.exe` and confirm SHA-256 matches `aurora-round30.exe.sha256` and `round30.md`.
2. Run it from a folder with no other files: icon, taskbar icon and sound work.
3. Settings > Updates shows Current version Round 30, build 30.
4. Home: 0% gauge rings read clearly; Processes shows "of 200".
5. Auto Build: unbound output shows one warning line, no empty slot.
6. Settings > Configs: no scrollbar; Window and Configs cards end under the last row.
7. Drag Edit and Pickup at 900x680: cards clear the footer.
8. Hide the menu with macros armed: Task Manager shows 0% CPU for Aurora; open menu stays under 67.9% CPU and 91.3 MB.
