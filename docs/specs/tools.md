<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Tools menu

Menu > Tools (`CONFIG_TOOLS`, default UI): a calculator, classical ciphers
and text encodings, RF calculations and unit conversions (user,
2026-12-24). The screen's state is one heap block of about 1.3 KB while it
is open.

## Behaviour

The Tools menu lists Calculator, Ciphers, RF calculations and Unit
conversion. In every view a held Esc goes back one level; in the lists a
short Esc does too.

### Calculator (`core/calc.h`)

- The digits type digits; `*` types an operator, pressed again within the
  long-press time it cycles `+ - * / ^ ( ) . %`; `#` types a function or a
  constant and cycles `sqrt( ln( log( exp( sin( cos( tan( asin( acos(
  atan( abs( pi e ans`. Up/Down (Left/Right) move the cursor, Esc deletes
  the character before it.
- Enter evaluates: `+ - * / %`, `^` (right to left, binding tighter than a
  unary minus: `-2^2` is -4), parentheses, `1.5e3` exponents. Angles are in
  degrees. `ans` is the last result. The result shows 12 significant digits;
  "Syntax error" or "Not a number" (a division by zero, `sqrt(-1)`) instead.
- The firmware's printf has no floating point: `calc_format()` writes
  numbers, fixed point from 1e-4 to below 1e10, else `1.5e-7`.

### Ciphers (`core/cipher.h`)

- Rows: the cipher with its mode, the key (Caesar and Vigenere only), the
  text; the result below, recomputed at each key. Up/Down choose the row.
  On the first row Enter/Right takes the next cipher, Left the previous,
  `#` switches encode and decode. The text and the key are typed with
  multi-tap as in the file editor.
- Caesar (key 1-25), ROT13, Atbash, Vigenere (key word, advancing on
  letters only), Morse (ITU-R M.1677-1, `/` between words), hex, base64
  (RFC 4648) and binary. Letters keep their case. A decode of a malformed
  text, or a bad key, shows "Bad text or key"; a result longer than 480
  characters is cut ("Result cut").
- These are puzzles and encodings, not security; encrypted traffic is not
  allowed on the amateur bands.

### RF calculations and unit conversions (`core/formulas.h`)

One form per formula: its inputs, then its outputs marked `=`, all
recomputed when an input changes. Up/Down move over all the rows. On a
number the keypad types a new value (`*` the decimal point, `#` the sign),
Enter or a move takes it, Esc deletes a digit or, with nothing typed,
goes back. On a choice Enter, Right or a key takes the next one, Left or
`*` the previous. Inputs out of range show "Out of range" in the title and
`-` for the outputs.

RF: power (dBm, dBW, W, mW, V and dBuV on 50 ohm, S units with S9 at -73
dBm below 30 MHz and -93 dBm above, IARU Region 1), VSWR / return loss /
reflection coefficient with mismatch loss and the power reflected and
delivered, the same from forward and reflected power, wavelength and 1/2,
1/4, 5/8 wave lengths with a velocity factor, free-space path loss (ITU-R
P.525: 20 log d + 20 log f + 32.45, km and MHz) with the level received,
radio horizon on a 4/3 earth (4.12 (sqrt h1 + sqrt h2) km), LC resonance,
L or C for a frequency, reactances, dB and power or voltage ratios, the sum
of two powers, matched pi and T attenuators, cable loss, Ohm's law, Doppler
shift.

Units: length, temperature, speed, mass, pressure, volume, energy,
frequency, angle, time. Value and the unit it is in; the outputs give it
in every unit of the kind.

## Tests

Catch2 `tests/unit/tools.cpp`: precedence and functions, errors, number
formatting, every cipher both ways and their errors, every formula
computing with its defaults, known RF values, conversions.
