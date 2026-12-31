<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# DTMF from the keypad

`CONFIG_DTMF_KEYS`, MD-UV3x0 and emulator. FM only.

## Behaviour

On the main screens, while an FM over is on the air, the keys 0 to 9 and `*` are
sent as DTMF (ITU-T Q.23) in place of the microphone. Setting `dtmf_keys`
(Settings > FM > DTMF keys):

- 0-9 and * (default): `#` stays the 1750 Hz tone.
- 0-9, * and #.
- Off: the keys do what they do in reception.

A digit lasts 100 ms with 100 ms of silence after it; 16 may wait. The microphone
comes back half a second after the last one. The PTT released earlier, digits
already typed still go out, 3.2 s at most, then the over ends as always. TX
inhibits and the TX timer end it at once.

Not while the over sends a recording, the PC's audio, an ID, a roger beep or a
tone tail, nor in one keyed by the VOX, nor with the keys locked.

## How

The UI queues digits (`core/dtmf_keys.h`), `OpMode_FM::updateDtmf()` stops the
microphone and starts the audio loop with them as its source. The HR_C6000 has
to take the line input instead of the microphone: `radio_setTxLineIn()` changes
only its register 0xE0, with the values `startAnalogTx()` uses at the start of an
over. An automatic recording of the over (FM TX through the MCU) is cut in two.

The tone generator of the AT1846S would need no MCU audio, but only its first
tone is known to work here, and no document with the second was found.

## Not checked

**Verify on radio**: that the source changes without a click or a gap in the
carrier, the deviation of the tones, a decoder reading fast typing.
