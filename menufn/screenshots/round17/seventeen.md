# Aurora Round 17

## Backup
- Tag on public repo before any change: `backup-2026-12-23-1129` at commit `4a075c4e9da08dfa954bf7926ffc649728219d93` (2026-12-23 11:29 UTC).

## Responsive pass
- Drag Edit: narrow-friendly header and scroll area; Sequence card scrolls inside body; no clipped header.
- Pickup: narrower chip gap at 900x680.
- Auto Build: kept card layout, checked at 900x680.
- Wall Retake: 2-row sequence at narrow width, 3 tiles per row then 2 centered; larger bottom card; smaller arrow gap.
- Prefire: compact one-row floating-status controls at narrow width, fitted label, tighter bottom rows; no scroll child.
- Crosshairs: narrower padding/gaps and clamped preview width at 900x680.
- Sound bar: hides feature title when narrow so controls use full width.
- Capture mode: hover tips disabled so popup/button focus does not add tooltip overlays.
- Kept: all tabs, one-button/one-slider/one-card style, boxes 59% darker, dark default with white text, no liquid glass, no helper text under buttons, no tiny fonts.

## Rating
- Fresh 1280x760, 1024x720, 900x680 screenshots.
- 3 independent agents per screen size scored every shot (108 shots total) 1-10 on looks, cleanliness, polish.
- Before: 8.24. After: 8.35 all shots; 8.48 UI shots only. Target 8.70 not reached.
- First-pass flaws: missing Drag Edit header in scroll view, Prefire tooltip/cramped rows, hidden-window proof showing runner console.
- Fixes after rating: restored Drag Edit header; replaced Prefire narrow overlay with compact row; hid console before hidden-window desktop capture (CI runner foreground terminal still appears in that proof).

## Performance (measured)
- Hidden idle: 0 frames, 0 presents, 0.000% CPU, 40.29 MB RAM, 11 loop wakeups, 0 audio device open (5.03 s).
- Armed states: 0 frames each; CPU 0.000% except Auto Build 0.310%.
- Menu open: 295 frames / 295 presents, 137.500% CPU, 91.07 MB RAM.

## Self-test and standalone proof
- Self-test: passed with 0 failures (including hidden_fire_cycle Drag Edit PASS 12 actions).
- Standalone empty-folder test: passed; standalone proof screenshots generated from an empty folder with only `aurora-round17.exe`.

## Open items
- Original JDSherbert WAV pack is not in the workspace. Synthesized WAV sounds are unchanged. Original-WAV note stays open.
- 25-window-hidden desktop proof on the CI runner shows runner console log, not a clean desktop; it is a proof shot, not UI layout. Owner can re-take on a clean desktop if a clean proof image is required.
- Drag Edit Sequence card is below the fold and scrollable at rest; owner can decide if a visible scroll hint is wanted.
- Popup corners/backdrop opacity and transition caption spacing remain polish candidates.
