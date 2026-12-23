# Aurora round 20 — polish report

Goal: raise the UI rating from round 19 (8.59) to 8.70 or higher with polish
only: no new features and no new tabs, keeping every round 19 property.

Result: UI-only average **8.70** (full 8.70, mid 8.71, narrow 8.69), up from
8.59. All-shot average 8.52 (includes the non-UI console proof shot 25).
4 rated loops used (fresh screenshots at 1280x760, 1024x720 and 900x680,
3 independent agents per size each loop).

## Fixes made this round

- Color pickers (24, 31, 33): moved to centered dialogs with fixed width
  and a dark backdrop, so a picker never covers the control that opened it.
- Crosshair code (28): dialog widened to 600 px with a single-line read-only
  field; the code fits on one line at all three sizes.
- Sparse lower areas balanced:
  - Rapid Edit (03): sequence chips centered, Summary rows spread evenly.
  - Edit Style (04): spare height split into even thirds, chip row centered.
  - Auto Build (06): output row and warning centered, chip row centered.
  - Wall Retake (07): chip row centered between header and footer.
  - Settings > Configs (14): fixed-height tiles spread evenly down the card.
- Settings > Window (13, 22, 23): card fills the page and rows spread evenly
  by card height, no quiet bottom strip.
- Presets popup (19): single-line import field, boxed Import button, compact
  height.
- Bind menus (20, 21, 32): open as centered compact dialogs.
- Dialogs and popups: a real dark scrim now sits behind every overlay dialog
  and popup, so pages dim evenly and never ghost through a dialog. Stronger
  0.62 scrim for pickers and bind menus.
- Analyzer dialogs (34-37): compact height; scanning dialog (35) increased to
  196 px so the progress bar has clear space above the buttons.
- Profile import/export dialogs (17, 18): widened to 720 px, wrap at 72 chars.
- Sound picker (27): whole rows only with clean bottom padding.
- Keybinds Hotkeys (11): panel fills the page height, key height up to 64.

## Kept from round 19

- Embedded `AURORA_ICON_ATLAS` and the app icon, 14 embedded WAVs
  (see `aurora-resources.txt` in this zip).
- A white icon on every sidebar tab (11 tabs), white `#FFFFFF` primary text,
  light gray only for hints and inactive text.
- Dark default theme, boxes 59% darker, one button/slider/card design.
- No helper text under buttons, no tiny fonts, no liquid glass.
- Hidden state 0 frames and 0.000% CPU (idle probe in CI).
- All tabs and popups; no new features or tabs added.

## Checks (final CI run)

- Full Windows build via the authoritative `build_aurora.bat`.
- Self-test: `selftest done: 0 failure(s)`.
- Embedded resources listed from the exe.
- Perf probe: idle hidden 0 frames, 0.000% CPU.
- Capture: 37 PNGs per size at 1280x760, 1024x720, 900x680.
- Standalone proof: `aurora-round20.exe` copied alone into an empty folder,
  resource list, self-test and capture run from that folder
  (`standalone-proof-1..3.png` in the zip).
- Release assets on `aurora-latest`: `aurora-round20.exe`,
  `aurora-round20-screenshots.zip`, `aurora-round20.exe.sha256`.

## Rating panel (loop 5)

| Size | Agent 1 | Agent 2 | Agent 3 | Average UI-only |
|------|---------|---------|---------|-----------------|
| 1280x760 | 8.69 | 8.71 | 8.69 | 8.70 |
| 1024x720 | 8.67 | 8.72 | 8.75 | 8.71 |
| 900x680 | 8.70 | 8.68 | 8.70 | 8.69 |

Overall UI-only average: 8.70. Details and remaining flaws: `ratings.txt`.

## Still needs the owner

- Real audio check by ear on a machine with a sound device: CI has no audio
  output, so playback is proven by the embedded WAV list, self-test and the
  on-screen "Playing ... (embedded WAV)" toast, not by listening.
- Optional: replace the 14 synthesized embedded WAV cues with a final sound
  pack if a different sound set is wanted.
