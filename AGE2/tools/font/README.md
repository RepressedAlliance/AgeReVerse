# Font checks

The former `font_compat_zh.py` did **not** inspect a font. It performed a
lossy Simplified-Chinese-to-Japanese-glyph substitution and belonged to an
abandoned workaround. It has been removed so it cannot be mistaken for a
release gate.

This directory now holds two narrow AGE2 helpers:

- `roles.py` makes the four choices in the shared AGE2 language selector use the
  locale's Common font, leaving speaker and message nodes untouched; see
  `AGE2/tests/imperial/test_font_roles.py`.
- [`strengthen_horizontal_bar.py`](strengthen_horizontal_bar.py) builds a renamed
  font copy whose U+2015 stroke matches the face's U+2014 thickness; see the
  [horizontal-bar postmortem](../../docs/postmortems/horizontal-bar.md).

Use the engine-neutral
[`Localization-MakeGamesSpeak/Tools-LetToolsHandleRepetition/font_coverage.py`](../../../Localization-MakeGamesSpeak/Tools-LetToolsHandleRepetition/font_coverage.py)
to compare a candidate font's Unicode cmap with one or more translation
tables. Coverage is only the first gate: line height, fallback, shaping,
clipping and runtime font selection still require in-game testing.
