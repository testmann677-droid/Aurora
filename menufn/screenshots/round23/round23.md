# Aurora round 23

## Accent color
All beige and warm accent colors are removed. The accent is now white (#FFFFFF) with a neutral white-to-charcoal ramp in Settings. Selected fills, focus rings, highlights, toggles, slider fills, badges and borders are white or neutral gray.

## Crosshair recolor
- The color resolver no longer replaces near-white picks with the accent color. It returns the chosen color.
- The color popup now requests a config save when the color changes, so the pick persists after restart and profile reload.
- All 12 crosshair styles use the chosen color. The color popup opens with a visible X and applies live while dragging.

## Wall Retake
- Activation row is centered as one group with a sized key chip.
- Sequence tiles scale with the card. Narrow and mid widths use two rows (3 + 2) with even gaps. Full width uses one centered row.
- Transition badges have wider arrow gaps (60/64 px) and narrower badge width so they never touch tile edges.

## Prefire
- Left card uses a uniform 11-row grid. Card height fits the rows and rows are spread evenly.
- No squashed block and no free space above the cards.

## Other layout fixes
- Drag Edit: short slider labels at narrow width so tracks are usable.
- Rapid Edit, Edit Style, Pickup and Auto Build: cards fit content or spread rows and sequence tiles to fill the card. No large dead bands.
- Crosshairs: editor viewport fills the card at narrow width.
- Edit Style: stacked full-width cards at every width.

## Pitch
No Pitch label, stepper or value text exists in the UI. On/Off sound pickers show the chosen sound at narrow width.

## Checks
- Full self-test: 0 failures (app and standalone empty-folder run).
- Hidden idle: 0 frames rendered, 0 presents, 0.000% CPU.
- Embedded icon atlas, app icon, 14 WAV cues and one icon per tab are kept.
- Screenshots at 900x680, 1024x720 and 1280x760. Color scan: only functional hue bars in the three color pickers show warm color.
- Ratings: narrow 8.87, mid 8.83, full 8.90. All above 8.70.
