# Aurora round 19

Backup tag: backup-2026-12-23-1353 (created before any edit).

## Fixes

1. Embedded icons and sounds in the single exe. No asset files or folder
   are needed next to aurora-round19.exe. The icon atlas and all 14
   synthesized WAV cues are compiled into the exe as named resources and
   loaded from the exe first. UI, popup open/close cues and the toast
   "Playing <name> (embedded WAV)" use only the embedded data.
2. Every sidebar tab and sub-tab has its own white icon from the embedded
   atlas. Icons are 18 px, one stroke weight, one stroke size, visible in
   the dark theme. No tab without an icon.
3. Normal text is pure white #FFFFFF. Primary labels and values use
   #FFFFFF; light gray is kept only for hints, inactive or disabled text
   and placeholder values.
4. Verification: the built exe was copied alone to a new empty folder and
   run there (list-resources, self-test, capture, and real proof
   screenshots standalone-proof-1..3 showing the exe in the empty folder
   with tab icons and the sound toast).
5. Full self-test, perf probe and fresh screenshots at 1280x760,
   1024x720 and 900x680, rated by 3 agents per size.

## Embedded resources in aurora-round19.exe

Icons:
- AURORA_ICON_ATLAS (RCDATA, 15859 bytes) - 336x144 icon atlas used for all tab icons
- AURORA_APP_ICON (RT_GROUP_ICON) - Windows app icon

Sounds (14 named RCDATA, synthesized WAV):
- AURORA_SOUND_POPUP_OPEN_1 (14156 bytes)
- AURORA_SOUND_POPUP_CLOSE_1 (14156 bytes)
- AURORA_SOUND_SELECT_1 (7982 bytes)
- AURORA_SOUND_SELECT_2 (8864 bytes)
- AURORA_SOUND_CANCEL_1 (11510 bytes)
- AURORA_SOUND_CANCEL_2 (13274 bytes)
- AURORA_SOUND_ERROR_1 (21212 bytes)
- AURORA_SOUND_CURSOR_1 (4454 bytes)
- AURORA_SOUND_CURSOR_2 (4454 bytes)
- AURORA_SOUND_CURSOR_3 (4894 bytes)
- AURORA_SOUND_CURSOR_4 (5336 bytes)
- AURORA_SOUND_CURSOR_5 (5336 bytes)
- AURORA_SOUND_SWIPE_1 (12392 bytes)
- AURORA_SOUND_SWIPE_2 (12392 bytes)

Original sound pack is still missing; the synthesized WAVs stay embedded
until real WAVs are supplied.

## Tab icons

White line icons of one stroke weight and size (18 px, 2 px stroke),
drawn from the embedded atlas, left of every sidebar label:
- Features: Home, Drag Edit, Rapid Edit, Edit Style, Prefire, Pickup,
  Auto Build, Wall Retake
- Tools: Crosshairs, Keybinds
- Settings (bottom): Settings
Sub-tab pills and popups reuse matching atlas glyphs.

## Text colour

Normal text, primary labels and values: #FFFFFF (AuroraTone returns pure
white at alpha >= 0.80). Light gray only for hints, inactive, disabled
and placeholder text (Not set, Unbound, Locked, disabled Save).

## Tests

- Build: GitHub Actions run 11 success (windows-latest).
- Self-test: 164 PASS, "selftest done: 0 failure(s)".
- Standalone exe in empty folder: same resource list, selftest 0 failures,
  3 real proof screenshots.
- Hidden state: 0 frames rendered, 0 presents, 0.000% CPU, 40.77 MB RAM,
  11 loop wakeups in 5.05 s.

## Rating average

Final capture, 3 agents per size, 36 UI shots per size (25-window-hidden
excluded as non-UI console proof):
- 1280x760: 8.61
- 1024x720: 8.59
- 900x680: 8.57
- Overall UI-only: 8.59; all-shot (incl. console proof): 8.41.
Target was 8.70. It is not reached; remaining minor flaws are listed in
ratings.txt.

## Release assets

Release aurora-latest:
- aurora-round19.exe
- aurora-round19-screenshots.zip
- aurora-round19.exe.sha256
sha256: 80206314e5671858b11ccab3b3fe03ce6308c5f1f7cca7070cb81c075cf21e5e
