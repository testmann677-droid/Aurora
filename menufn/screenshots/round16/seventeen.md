# Aurora round 16: seventeen phase items

Statuses below cover what CI run 51317509845 proved. The round 15 list was not in this workspace, so unlisted phases are marked not verified.

| Item | Status | Evidence |
| --- | --- | --- |
| F1 Wall Color Analyzer | DONE | Screenshots 34-37; self-tests for detect, prompts, Esc keep, F1 default and rebind, F1 free |
| Exact F1 flow text, no color name | DONE | Prompt text visible in 34-37; self-tests pass |
| Advanced manual color values and offsets | DONE | Advanced section in Prefire card; values hidden in normal flow |
| Phase 2 shared typed sequence model | DONE | Self-tests: model covers every engine, delay edit pushes to engine, branches evaluate, save/parse roundtrip |
| Phase 10 per-tab sound controls | DONE | Self-tests for every macro tab, serialize and load; embedded sounds play in standalone exe |
| Perf hidden 0 frames | DONE | `aurora-perf.txt`: idle_hidden frames 0, presents 0, CPU 0.000%, RAM 40.18 MB; all armed states 0 frames, 0.000% CPU |
| Standalone icon, taskbar icon, sound | DONE | Empty-folder run; `standalone-proof-1/2/3.png`; embedded RCDATA 1, 101 and 201-214 |
| Settings remembered | DONE | Self-tests: theme, accent, animations, sounds, hotkeys, prefire, keybinds, crosshair, profile survive close/reopen |
| Suspend holds auto build | DONE | Selftest binding setup fixed; all suspend tests pass |
| Tab sequence | DONE for full and mid | Sidebar order matches titles; narrow 900x680 clips right side of several pages |
| Narrow 900x680 layout | NOT DONE | Clipping seen in narrow shots; needs per-tab layout pass |
| Phase 1 (open from round 15) | NOT DONE | No change verified in this run |
| Phase 14 dead-code cleanup | NOT DONE | No dead-code removal in this run |
| Other round 15 open phases | NOT VERIFIED | Source list absent from workspace |

## Owner notes
- Original JDSherbert WAVs were absent. The 14 WAVs named in `aurora.rc` were synthesized (44.1 kHz, 16-bit mono) so embedded sounds work. Replace with the original pack when available.
- No `.aurora` profile files existed in the workspace, so private `AuroraBackup` has no `profiles/` folder.
- Public `Aurora` excludes the bad-name profile, old backups, `_sync/`, tarballs and build outputs. Private `AuroraBackup` holds the full working `menufn/` tree from the workspace.
- Perf before/after: round 15 baseline absent. Round 16 hidden: 0 frames, 0 presents, 0.000% CPU, 40.18 MB RAM over 5.03 s.
