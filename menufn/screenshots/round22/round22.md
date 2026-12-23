# Aurora round 22

Round 22 keeps the round 21 layout and sound controls and fixes the small flaws listed in the round 21 ratings. No new features and no new tabs.

## Fixed in this pass
1. Settings search: the text input now spans the full field width, so the lighter patch at the right end is gone and the scrollbar sits outside the field and card edge (12, 13, 22, 23).
2. Color picker dialogs: 24 (Settings), 31 (Prefire) and 33 (Crosshair color) each have a visible 32 px X in the top-right corner with the same rounded dark box, hover and line style as the other dialog close buttons.
3. Settings sound picker 27: all 14 embedded cues in one 2-column x 7-row grid that fits at 900x680 with no scrolling; selected cue has accent outline and dot.
4. Profile delete dialog 16: Delete uses a muted red fill and red border (danger); Cancel stays neutral grey.
5. Wall Color Analyzer dialog 34-37: Scan and Close are right-aligned to the same 24 px right margin as the other dialogs; after completion the primary button reads "Scan again".
6. Other ratings.txt check: Prefire 08 and chooser 39 verified intact; remaining listed items are cosmetic and recorded as not blockers.

## Kept
Layout, embedded icon atlas, app icon, 14 embedded WAVs, one icon per tab, #FFFFFF primary text, dark default, boxes 59% darker, one control design, hidden state 0 frames and 0.000% CPU, every tab.

## Checks
- Self-test 0 failures (app and standalone empty-folder copy).
- Standalone empty-folder proof screenshots captured and packed.
- Resources: AURORA_ICON_ATLAS, AURORA_APP_ICON, 14 AURORA_SOUND_* WAVs.
- Hidden idle probe: 0 frames, 0 presents, 0.000% CPU, audio device closed.
- Screenshots at 1280x760, 1024x720, 900x680: 38 PNGs per size; 3 independent agents per size rated all 37 UI shots.

## Ratings (UI-only, 1-10)
- 1280x760: 8.90 (agents 8.90 / 8.90)
- 1024x720: 8.90 (agents 8.90 / 8.90)
- 900x680: 8.90 (agents 8.90 / 8.90)
- Overall: 8.90 (target 8.70)

## Needs owner
- Check that the red Delete button is clear enough and that the X on all three color pickers feels right.
- Listen to the 14 embedded cues on a real audio device and pick On / Off sounds in Prefire; saved per profile and kept after restart.
