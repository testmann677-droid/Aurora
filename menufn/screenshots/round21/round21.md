# Aurora round 21

Round 21 keeps every round 20 fix (8.70) and answers the owner's Prefire narrow-window notes and sound-control rework.

## Prefire layout
- Removed the dead band under the page header: cards now start at `content.Min.y + kAuroraStatusHeaderHeight - 6` (was +16) and fill the page height.
- Left Wall Color Analyzer card: even 8 px vertical gaps on top rows at all sizes; compact x/y/w/h rows tightened to y+28 / bottom y+54; Show scan box and Floating status rows share the free height between the fields and the bottom Cooldown / Scan rate grid with one even gap; bottom padding 12/16. No row overlaps at 1280x760, 1024x720 or 900x680.
- Right Trigger card fills the page height; rows spread evenly with the same extra gap (16 + spread, spread capped at 24).
- Bottom bar space 58 -> 55 so card content above is not clipped.

## Sound controls
- Pitch control removed from every feature bar: no Pitch label, no +/- stepper, no pitch value text anywhere. Settings General loses the Pitch variation toggle and Pitch steps slider.
- Fixed pitch per action: On always plays +3 semitones, Off always plays -3 semitones; On is always the same higher-pitched cue than Off.
- Prefire bar: `Prefire | On Off Beep | On: <cue> v  Off: <cue> v | Preview On Preview Off`. Other features: `[Name] On Off Beep | Preview On Preview Off`. Fits at 900x680 with no cut control.
- Sound chooser dialog lists all 14 embedded AURORA_SOUND_* cues by name in 2 columns x 7 rows, marks the selected cue, closes with X or Esc, and previews the fixed-pitch cue on select (new capture 39-prefire-sound-chooser.png).
- Per-profile persistence: each feature stores `onSoundIndex` and `offSoundIndex`; config `soundFeature` line appends the two indices and old lines still load (version stays 13). Settings cue sound sets On and Off to the same cue.

## Kept
Embedded icon atlas, app icon, 14 embedded WAVs, one icon per tab, #FFFFFF primary text, dark default, boxes 59% darker, one button/slider/card design, no helper text under buttons, no tiny fonts, every tab, hidden state 0 frames / 0.000% CPU.

## Checks
- Self-test 0 failures (app and standalone empty-folder copy); new round 21 serialize/load checks pass.
- Standalone empty-folder proof screenshots captured and packed.
- Resources: AURORA_ICON_ATLAS, AURORA_APP_ICON, 14 AURORA_SOUND_* WAVs.
- Hidden idle probe: 0 frames, 0 presents, 0.000% CPU, audio device closed.
- Screenshots at 1280x760, 1024x720, 900x680: 38 PNGs per size; 3 independent agents per size rated all 37 UI shots.

## Ratings (UI-only, 1-10)
- 1280x760: 8.80 (agents 8.80 / 8.80)
- 1024x720: 8.85 (agents 8.80 / 8.90)
- 900x680: 8.74 (agents 8.77 / 8.70)
- Overall: 8.80 (target 8.70)

## Needs owner
- Listen to the 14 embedded cues on a real audio device and pick the On and Off cues in Prefire; saved per profile and kept after restart.
- Optional: replace any WAV in the sound pack if a cue does not fit the game.
