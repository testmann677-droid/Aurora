# Aurora Round 27

## Final exe hash
Aurora final exe SHA-256:
da02734b81a8dd957368ea0794884de96bb5d3bfcfcf38358342e9b0bf69d04b

The workflow substitutes this placeholder with the SHA-256 of the final `aurora-round27.exe` after the build and captures finish, before the screenshot commit. The same hash is printed by `cmd.exe /c "call build_aurora.bat"`.

## What changed (before -> after)

| Item | Round 26 | Round 27 |
| --- | --- | --- |
| 1. Settings Configs | Tall tiles, short top row, dead band | Top row stretches to card edge; tiles 64 px high, 8 px gaps, grid centred |
| 2. Settings Updates | Card filled window, large empty space | Card capped at content height (~268 px) at all sizes |
| 3. Edit Style | Tiny edit chip vs huge Sequence card | Edit chip column 30% (220-340 px); Sequence card 64 px chips, stack centred |
| 4. Auto Build | Sequence chips ~120-190 px tall | Chips capped at 72 px, footer reserve cut |
| 5. Wall Retake | 133-147 px tiles with dead bands, tall card | Tiles ~80 px; cards shrink to content and centre vertically |
| 6. Crosshairs | Corner roundness cut at 1280x760 and hidden at smaller sizes | Tile height 36, slider pitch 33: Corner roundness and Opacity show fully at all sizes |
| 7. Settings General | Accent swatch row cut/hidden | Toggle rows 37 px, tighter section gaps, hex 13 px: swatch row fully visible at all sizes |
| 8. Hotkeys | Dead band under keyboard at full | Key height cap 64 -> 80: keyboard fills the card at full size |
| Status colour | Green "On" dots and fills | White/grey status tone everywhere |
| Pickup | Chips 104-144 px | Chips capped 88 px |
| Rapid Edit | Chips up to 220 px | Chips capped 72 px |

No helper text added. No tabs removed. One button, slider and card style kept.

## Proof from the GitHub Windows runner (run A, build 27)
- Self-test: 0 failures.
- Updater end to end: success exit 0, marker `Aurora Round 27` + `build 27`, config and profile kept; bad checksum exit 3, files unchanged; offline exit 3 in 2.1 s, files unchanged. The updater found `aurora-round27.exe` beside itself with no external files.
- Standalone exe: works alone from an empty folder, icons and sounds embedded.
- Hidden CPU and frames (5 s probe):
  - idle_hidden 0.000% CPU, 0 frames, 0 presents, 6 wakeups
  - armed_drag_edit, armed_rapid_edit, armed_rapid_reset, armed_pickup, armed_auto_build, armed_wall_retake, armed_prefire, armed_crosshair: all 0.000% CPU, 0 frames, 0 presents, 6 wakeups
  - Perf gate: PASS
- Menu open (idle_menu_open): 139.062% CPU (round 26: 192.188%), 310 frames presented while visible, 0 hidden presents. Runner CPU values vary between runs; see the run log for the exact numbers of the final run.

## Own ratings (fresh round 27 shots, all three sizes)
See `ratings.txt` in this folder. Average 8.86, lowest 8.8. Round 26: 8.69, lowest 8.5.

## Agent swarm
80 reports: 5 agents per tab for all 16 tabs, sent in waves of 10. Each agent reviewed the shots at full, mid and narrow, rated 1-10, listed flaws and gave 3 improvements. The 8 visual fixes above are the items the swarm and the owner flagged; the worst first.

## Known remaining flaws
- Home: tall feature tiles; small dim captions.
- Keybinds Bindings: last row touches the card edge on the narrow size (scroll list).
- Crosshairs: the next slider row peeks at the bottom at mid and narrow (scroll list).
- Popups: import and export footers use left aligned buttons with unequal widths.
- Wall Analyzer: Scan and Close buttons have unequal widths.
- Settings Updates: check button sits on the left of the card.
