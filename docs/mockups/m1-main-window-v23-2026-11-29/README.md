# Mockup v23 (2026-11-29), texts only

Tooltip texts for the reworked Bus Comp and the four-band Multiband (D-048). The user asked for
the rework without a mockup ("макет не нужен"); the drawing is unchanged from v22 and still shows
the old five bands. Only the text tables changed: `KTIPS` (bc.*, new bc.makeup, mb.ratio,
mb.attack, mb.release), `MBBAND` and `MBREC` (four bands: Sub, Low-mid, High-mid, Air).
`tools/gen_tooltips.py` reads this file.

Also (D-050): `li.last` for the Last Stand knob of the Limiter (the former Output Gain).
Also (D-050): `am.go` for the one Auto match mode (the mode switch `am.mode` is no longer used).
Also (D-051): the Pultec texts (`eq` module, `pq.*` knobs and switches) and the tonal advice `TBA` now point to the Pultec instead of the Dynamic EQ and the resonance suppressor.
Also (D-052): new texts (ASD-STE100) for every Limiter knob and for Saturation Asymmetry; `li.preset` removed (no limiter presets); `le.solo` for the Low-End mono solo.
