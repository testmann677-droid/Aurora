# Aurora Round 31

Round 31 is the bug and speed round. It fixes real control and layout bugs, lowers CPU and memory, keeps every hard gate, and refreshes all screenshots.

## What changed in plain words

### Speed and resource use
- The visible menu now uses accurate 1 ms timer pacing instead of the coarse wait. The hidden path drops the timer completely.
- The menu is paced only while it is visible; when the menu is hidden or a macro is armed, the loop sleeps and draws nothing.
- The system monitor checks once every 2 seconds instead of every second, and it reads the temperature only when a real sensor exists.
- A stale CPU sample is skipped right after the PC resumes from idle, so the first reading is not a fake spike.
- CPU, RAM and process cards use real readings only when a sample is valid. The process gauge limit now follows the real process count.

### Control and logic bugs fixed
- Home: RAM card click area no longer leaks past its card.
- Hidden path: recorders are cancelled, the hotkey capture gate is released, and unsaved config changes are saved before hiding.
- Utility stop now releases the wall hold and resets its guards. Drag stop runs under the shared state lock. Wake worker and macro state use safer locking.
- Pickup delay, trigger and auto trigger values are clamped, and pickup delay changes clear the old measured interval.
- Manual sequence delays are capped per feature: 250 ms for Drag, Edit Style, Rapid and Pickup; 2000 ms for Prefire. The old 9999 ms stale value can no longer survive.
- Sequence import pushes values into the live engines. Sound selection index, keybind codes and invalid hotkeys are clamped to valid values.
- Rapid Reset plays its cue. Rapid mode chips save the right code. Edit Style status is inert when blocked. Drag clear X cancels the recorder. Wall capture ignores clicks outside its tiles and shows capture feedback.
- Auto Build, Pickup, Wall Retake and Edit Style show "Unbound" instead of a misleading "Click to set key" when no key is set.

### UI polish from the rating pass
- Update banner is grey with white text instead of red, so the whole app stays white and grey.
- Color picker hex text is larger and brighter.
- Auto Build sequence tiles fill the tall card better.
- Wall Retake arrows, gap tiles and unbound borders are brighter.
- Wall Retake at 900 px widens the two rows cleanly: row 2 aligns under column 0 and an elbow connector shows the wrap.
- Sound picker has a title and a close button.
- Settings > Updates has a full-width Check for updates button.
- Wall Retake bind popup says "Wall Retake build key" / "Wall Retake wall key" instead of "Place Building slot".

## Hard gates: Round 30 before, Round 31 after

| Gate | Round 30 | Round 31 | Limit |
| --- | ---: | ---: | --- |
| Menu hidden / armed | 0 frames, 0.000% CPU | 0 frames, 0.000% CPU (all 8 armed cases) | 0 frames, 0.000% CPU |
| Menu open CPU | 62.813% | 35.095% | <= 62.8% |
| Menu open RAM working set | 21.19 MB | 17.84 MB | <= 21.19 MB |
| Menu open private memory | 72.54 MB | 72.13 MB | <= 72.54 MB |
| Menu open frames (5 s) | 112 | 106 | about 112 (gate 95-135) |
| Audio device while idle | 0 | 0 | closed |
| HUD | under 1% | under 1% (unchanged path, no new work) | under 1% |
| Self-test | 166 checks, 0 failures | 180 checks, 0 failures | 166 checks, 0 failures |
| Updater end-to-end | PASS | PASS (exit 0, marker "Aurora Round 31\nbuild 31", config/profile replaced) | PASS |

More checks were added for GPU temperature range, process gauge cap, CPU gauge validity, sequence delay clamp and hotkey normalization. No existing check was weakened.

## Screenshots and ratings

Fresh screenshots were captured at 1280x760 (`full`), 1024x720 (`mid`) and 900x680 (`narrow`), plus standalone proof shots.

- 9 independent raters: 3 per size. Each rated all 39 UI shots for looks, cleanliness and polish (1-10), listed flaws and gave 3 improvements.
- Overall average across 351 UI scores: **9.13**.
- Each rater average: 9.12, 9.13, 9.14 (full); 9.14, 9.14, 9.09 (mid); 9.12, 9.11, 9.13 (narrow).
- Lowest single score: 9.00. Lowest tab average: 9.06 (Prefire). Every tab is 9.0 or higher.
- `25-window-hidden.png` is a non-UI proof shot and is excluded as N/A.
- Full per-shot reports, flaws and 3 improvements per shot are in `ratings.txt`.
- After the rating pass, narrow rater 3 pointed out the Wall Retake bind popup title. It was changed to "Wall Retake build key"; that popup scored 9.00 or higher before the label fix.

## Release and report links

- Release tag: https://github.com/testmann677-droid/Aurora/releases/tag/aurora-latest
- `aurora-round31.exe`: https://github.com/testmann677-droid/Aurora/releases/download/aurora-latest/aurora-round31.exe
- `aurora-round31-screenshots.zip`: https://github.com/testmann677-droid/Aurora/releases/download/aurora-latest/aurora-round31-screenshots.zip
- `aurora-round31.exe.sha256`: https://github.com/testmann677-droid/Aurora/releases/download/aurora-latest/aurora-round31.exe.sha256
- Ratings: https://github.com/testmann677-droid/Aurora/blob/main/menufn/screenshots/round31/ratings.txt
- This report: https://github.com/testmann677-droid/Aurora/blob/main/menufn/screenshots/round31/round31.md
- All older release assets are kept. The release now holds 48 assets: 45 older ones plus the 3 round 31 files.

## SHA-256

Final `aurora-round31.exe` SHA-256:

```
2c397c3ae5bc3044fab62e04b0bc09e78fe9e3f7d3ee6c980e401efa17f7be95  aurora-round31.exe
```

## Owner check list

- [x] Fresh backup tag `backup-2026-12-25-2107` created at `84909f8` before changes.
- [x] Temporary `.github/workflows/aurora-backup.yml` removed from main.
- [x] Bug and speed fixes pushed in small groups.
- [x] Every tab kept; all screenshots reshot at all three sizes.
- [x] Self-test 180 checks, 0 failures; updater end-to-end green.
- [x] Menu hidden/armed 0 frames and 0.000% CPU; menu open well under CPU, RAM and private limits.
- [x] 3 raters per size; overall average 9.13, no tab under 9.0.
- [x] Release on `aurora-latest` with the 3 new names; older assets kept.
