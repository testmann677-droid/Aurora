# Aurora Round 18 report

Round 18 is polish only: no new features and no new tabs. Backup tag `backup-2026-12-23-1218` was created before changes.

## What changed

- Popup corners: every popup, menu, picker and analyzer dialog uses the same 16 px rounded radius as cards.
- Backdrop dim: one 50 percent scrim behind all popups and dialogs, so the page reads dimmed the same way on every tab.
- Inactive contrast: disabled rows, Bind 2 labels, sliders and captions are brighter but still secondary.
- Transition captions: `0 ms` and `Always` sit in pill badges with wider gaps on Pickup, Auto Build and Wall Retake; no layout move.
- Drag Edit: `Scroll for Sequence` hint sits in the header whitespace; header stays pinned; scrollbar is thicker.
- Extra polish from rating loops: selected sound row highlight and left dot, larger brighter color picker hex, tighter Wall Color Analyzer dialog, `1 step` wording.

## Rating loops

- Loop 1 (first round18 capture): full 8.62, mid 8.75, narrow 8.62 (UI-only); overall 8.66. Fixed top flaws: hint overlap, faint Bind 2 rows, quiet hex text, empty analyzer middle, dim strength.
- Loop 2 (final capture): full 8.77, mid 8.77, narrow 8.75 (UI-only); overall 8.76. All 36 shots including the non-UI hidden proof shot: 8.61.
- 3 independent agents rated every shot per size in each loop (9 agents per loop). Ratings are in `ratings.txt`.
- Target 8.70 reached on the UI shots in loop 2 (2 loops).

## Checks

- Full self-test: 0 failures (CI).
- Standalone exe proof: passed in an empty folder (CI).
- Hidden state: 0 frames, 0 presents, 0.000 percent CPU, about 40 MB RAM (CI perf probe).
- No clipping found at 1280x760, 1024x720 or 900x680.

## Still not perfect

- Rapid Edit, Edit Style, Auto Build and Wall Retake cards still have empty lower space; Wall Retake pills are close to tiles on the 5-step row.
- Prefire left card bottom is dense; Settings Window shows raw `VK 19`; Settings Configs empty state is sparse.
- Popup action buttons are plain; presets list has weak row separation; import/export code box is tight; color pickers cover nearby controls.
- Hidden-window proof shot shows the CI runner console log instead of a clean desktop; it is not a UI shot and is excluded from the UI average.
- No new features were added, so the remaining flaws are layout-density and popup-content polish.

## Needs the owner

- Check the final look on a normal Windows desktop monitor at 100 percent and 125 percent scaling.
- Provide the original WAV pack if the synthesized sounds are not the wanted source; that note stays open.
- Decide if the hidden-window proof shot should be captured on a clean desktop instead of CI.
