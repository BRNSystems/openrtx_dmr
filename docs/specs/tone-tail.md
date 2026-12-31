<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# CTCSS and DCS Tail Elimination

## Behaviour
On PTT release in FM with a TX tone, the radio keeps the carrier for a short
tail and changes the tone signal so receivers close their squelch before the
carrier drops: a CTCSS phase reversal (120° or 180°, a setting) or the DCS
turn-off code (134 Hz for ≈ 200 ms). On receive with a tone, a phase
reversal or turn-off closes the squelch at once instead of waiting for the
carrier to drop.

### What is built now (2026-12-23)

- **DCS channel:** for the tail the TX sub-audio switches from the DCS
  word to a 134.4 Hz tone (the DCS bit rate, the value the driver already
  writes as the CDCSS bit clock), the turn-off code.
- **CTCSS channel, On:** for the tail the CTCSS tone is switched off and the
  carrier stays ("no-tone tail"). A receiver with tone squelch closes when
  its decoder loses the tone, before our carrier drops.
- **CTCSS channel, 120 or 180 degrees** (2026-12-31): the tone stays on, its
  phase turned by that much, and the carrier drops after the tail. A decoder
  that follows the phase sees the tone vanish at once. Which of the two a radio
  wants depends on its maker; 180 is the usual one, 120 is common in amateur
  radios.
- The microphone is disconnected for the tail: the tail is silent.
- Receive is unchanged: the AT1846S CDCSS and CTCSS detectors drop their
  flag when the code or tone stops, and OpMode_FM already closes the
  squelch on that flag every 30 ms. Detecting the 134.4 Hz turn-off tone
  while the DCS detector runs is not done (two detectors at once: not
  documented).

Settings (FM menu): "Tone tail" Off, On, 120 degrees, 180 degrees (default Off), "Tail time" 50 to
1000 ms in 50 ms steps (default 200 ms). Off, or a channel without a TX
tone: the carrier drops at PTT release as before.

### Turning the phase
No document at hand names a register of the AT1846S that sets the phase of the
tone, and the public copies of its programming guide that were found show only
an extract (searched 2026-12-31). So the phase is turned with the frequency:
for 20 ms the tone runs 25 Hz too fast for 180 degrees, or 16.67 Hz for 120, and
then at its own frequency again (`core/tone_tail.h`). The receiver sees a phase
that slides over in two to five cycles, and then a steady tone that is turned
around.

This needs a tone generator that goes on with its phase when 0x4A is written.
**Not measured**: look at the demodulated tone with an SDR. If the chip starts
the tone anew instead, the turn is a random one and "On" is the better choice.
The two writes are 20 ms apart by the scheduler; one ms late is 9 degrees.

## Interfaces
- Settings (appended): tail mode (2-bit field: 0 off, 1 on, 2 and 3 for 120
  and 180 degrees), tail length in ms (uint16).
- rtxStatus (behind the flag): tail length in ms, 0 when off.
- `radio_setToneTail(bool)` (`interfaces/radio.h`): replace the TX tone by
  its tail signal, or restore it, with the carrier on. Targets with
  `CONFIG_TONE_TAIL` implement it.
- OpMode_FM handles the tail as a state after TX: status stays TX until the
  tail ends; the AT1846S driver gets named setters
  (`enableTxDcsTurnOff()`, `disableTxSubaudio()`).

## Hardware facts
- TX sub-audio select, AT1846S reg 0x4E bits 10:9: 11 CTCSS, 10 CDCSS; reg
  0x4A: CTCSS1 frequency in 0.01 Hz, also the CDCSS bit clock (`AT1846S.h`;
  [hardware-facts.md](../hardware-facts.md) 5, code: verify on radio).
- The turn-off code as a 134 Hz tone for ≈ 200 ms: from the earlier text of
  this spec (behaviour of a reference driver); no standards document at
  hand. **Verify** against a commercial radio.
- CTCSS phase reversal on the AT1846S: no register known; done with the
  frequency, see above.

## Edge cases
PTT pressed again during the tail: the tone comes back and the microphone
reconnects, without a gap in the carrier. A TX inhibit during TX or the tail
stops transmission at once. A confirmed recording send may bypass the UI
inhibit, but never a hard inhibit. Reconfiguration during the tail reapplies
the tail signal; disabling the tone or tail ends TX. A mode change during the
tail: OpMode_FM's `disable()` turns the radio off.

## Tests
Host: `FM Tone Tail Test` covers inhibit, reconfiguration, PTT and expiry
transitions with simulated radio and audio interfaces.

Radio: a second radio with tone squelch shows no squelch tail noise, on a
CTCSS and on a DCS channel; PTT pressed again in the tail; TX LED and the
TX state on screen last the tail time.

## Isolation
`CONFIG_TONE_TAIL` (MD-UV3x0); inside `OpMode_FM`, `radio_UV3x0.cpp` and
`AT1846S.h`; commits: drivers, rtx, core (settings), ui.

## Open
- Whether the AT1846S keeps the phase of the tone when 0x4A changes: to be
  measured with an SDR.
- Whether the AT1846S can detect the 134.4 Hz turn-off while its CDCSS
  detector runs.
