# Aurora Round 28

## Final exe hash
Aurora final exe SHA-256:
adae83764616b909db60f92ba38db386a5ab440972ed310c7227bbc919669f0b

The pipeline substitutes this placeholder with the SHA-256 of the final `aurora-round28.exe` after the build and captures finish, before the screenshot commit. The same hash is printed by `tools/aurora-provenance.ps1` in `provenance.txt` and by `aurora-round28.exe.sha256` on the release.

## What changed per item (before -> after)

| # | Item | Round 27 | Round 28 |
| --- | --- | --- | --- |
| 1 | Home | Tall gauge tiles, dim captions | Gauge tiles ~45 px shorter; caption text 13 -> 14 px and brighter; macro tile cap 104 -> 86 px |
| 2 | Drag Edit | Sequence card stretched full height, chips ~455 px wide | Card fits content (~44 px chips); chips capped at 280 px and centred; arrow gap 56 px for readable badges |
| 3 | Rapid Edit | Summary rows ~85-100 px pitch under chips | Sequence and Summary cards fit content, stack centred; Summary rows 46 px |
| 4 | Edit Style | "1 step" and "Style: Normal" tiny and dim | Captions 14 px in bright grey (0.97) |
| 5 | Pickup | Delay shown 3 times, dead band, tall cards | Delay shown once (slider); Timing card has 3 tiles (Last measured, Steps, Total time); both cards fit content and centre |
| 6 | Auto Build | Output card ~175 px tall with one chip | Output card ~120 px (48 px chip row); captions brighter |
| 7 | Wall Retake | Dim "Sequence" caption, small unset-key text | Caption bright grey; key labels 17 -> 18 px, unset keys 0.80 -> 0.96 brightness |
| 8 | Prefire | Dim "Not set" line, small X/Y/W/H | Status line 14 px bright grey; X/Y/W/H labels 13 -> 14 px bright |
| 9 | Crosshairs | Next row peeked out at mid and narrow | Style tiles 26 px, slider pitch 27 px; all sliders plus Color show fully at all three sizes |
| 10 | Keybinds Bindings | Last row touched card edge at narrow | 8 px bottom inset; row snap stays |
| 11 | Keybinds Hotkeys | Unassigned key labels too dim | Label brightness 0.56 -> 0.80; row gap 7 -> 5 px |
| 12 | Settings General | Off toggles low contrast | Off track brightened (0.40 -> 0.62), knob 0.80 and border 0.30; hex 13 px bright |
| 13 | Settings Window | Quiet band under last toggle at full | Row spread 16 -> 34 px fills the card; off toggles brighter |
| 14 | Settings Configs | Dim captions, grid did not fill card | Tiles grow 64 -> 96 px to fill the card; labels 14 px bright; "No saved profiles." bright |
| 15 | Settings Updates | Button left aligned, card small | Button spans the card width; card 268 -> 320 px; labels bright |
| 16 | Wall Analyzer | Unequal buttons, both left | Scan and Close are equal 180 px, centred pair |
| 17 | Popups | Import/export footers left aligned, unequal | Import-by-code: equal 180 px centred pair; Export: three 180 px buttons centred; Saved crosshairs Import spans the card |

Global: sequence transition badges 12 -> 13 px and brighter; switch off state and captions raised in brightness, not shrunk. No tabs removed. No helper text added. White/grey only. Version is build 28 / "Round 28".

## Rules kept
- Dark black/grey theme, white text, one button, slider and card style.
- Content boxes darker than the background.
- Every tab kept. No tiny fonts added; contrast came from brightness.
- Exe alone works: 17 embedded resources, icons and sounds inside.

## Proof from the GitHub Windows runner
- Provenance script `tools/aurora-provenance.ps1` runs on the Windows runner and writes `provenance.txt` (commit, run URL, OS, runner image, exe size, exe SHA-256, resource count). It is inside the screenshot zip.
- Self-test: 0 failures.
- Updater end to end: success exit 0 with marker `Aurora Round 28` and `build 28`, config and profile kept; bad checksum exit 3, files unchanged; offline exit 3 in ~2.1 s, files unchanged. The updater found `aurora-round28.exe` beside itself with no external files.
- Standalone proof from an empty folder: passed; icons and sounds embedded.
- Hidden CPU and frames: idle_hidden and all 8 armed cases 0.000% CPU, 0 frames, 0 present calls, 6 wakeups. Perf gate PASS.
- Menu open: keep at or below round 27's 164.7% CPU. The perf gate fails the build if menu-open CPU is over 164.7%. See the run log for the exact final numbers.

## Own ratings (fresh round 28 shots, all three sizes)
Average 9.02, lowest 8.9. Round 27: 8.86, lowest 8.8. Full list and worst flaw per tab in `ratings.txt`.

## Agent swarm
85 reports came back: 5 agents for each of the 16 tabs plus 5 for popups, sent in waves of 10. Each agent saw the round 27 shots and source, rated 1-10, listed flaws and gave 3 improvements. The 17 fixes above follow those reports and the round 27 list.

## Known remaining flaws
See `ratings.txt`: main ones are the wide Keybinds label gap at full, the soft cut below the Settings General list at mid and narrow, and the empty page below the Updates card.
