<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# fast-backup: faster backup, verify and restore over the host link

Branch `fast-backup`, from `mduv3x0p-features` at `ead6c73c`.

## Done

- Cause of the 10 kB/s: `Port.read()` asked pyserial for 4096 bytes with a
  50 ms timeout, so every response (about 520 bytes) waited out the timeout:
  one 512-byte read per 50 ms. Measured on the emulator: 9.9 KiB/s, as on
  the radio.
- scripts: `Port.read()` returns what has arrived; CRC with
  `binascii.crc_hqx` (the bit loop cost about a minute per 16 MiB); SLIP
  decoder unescapes a whole frame at once; `Link.pipeline()` keeps up to 16
  commands in flight (at most 768 encoded bytes, the radio's USB buffer is
  1024), resends the unanswered ones when a response is missing; NVM reads
  and the page writes of one sector in restore go through it; `--verify`
  names the ranges where the two reads differ.
- core: the host link thread reads on without sleeping while a whole
  64-byte chunk came in.
- drivers: STM32F4 VCOM write polls for the end of a transfer every 50 us
  instead of every 1 ms (same 500 ms timeout).
- docs: `MDUV380_HOSTLINK.md` 2.11 and 3.1 (several commands in flight;
  no protocol change, PING unchanged, NVM_READ still 512).
- Tests: `Pipeline` and `Verify` classes in `scripts/test_rtxctl.py`, a
  fake port that answers in order and can lose responses.

## Measurements (emulator, 16 MiB flash)

| | before | after |
|---|---|---|
| NVM read | 9.9 KiB/s (256 KiB in 25.9 s) | 2.2 MiB/s with the old firmware, 8 in flight; about 4 MiB/s with 16 and the thread change |
| `backup --verify` | about 55 min (extrapolated) | 8.4 s |
| `restore`, nothing to write | | 4.7 s |
| `restore`, 1 MiB changed | | 7.4 s |

One in flight with the old firmware: 470 KiB/s (the thread's 1 ms sleep).

## Radio estimate (not measured)

USB full speed bulk: at most 19 packets of 64 bytes per 1 ms frame, about
1.2 MB/s; a 512-byte response is 9 packets. Per response the radio reads
the SPI flash (21 MHz, about 0.3 ms) and writes to USB; the write used to
wait in steps of 1 ms, so at most about 400-450 kB/s with commands queued,
about 170 kB/s with one in flight (thread sleep, write, PC turnaround).
With the 50 us poll: perhaps 600-800 kB/s. 16 MiB: 20-60 s per read,
instead of 27 min.

## Next step

- Radio check: `rtxctl.py backup DIR --verify` with the new script on the
  firmware now on the radio (read only, no flashing), and report the time.
  Then, after flashing this branch (needs approval), again.

## Decisions

- No protocol change: a larger NVM_READ would need bigger frame buffers on
  the radio (heap) for a small gain once requests are pipelined.
- Pipelining only for commands that can run twice (reads, NOR page writes).

## Radio checks (need the user's approval)

- [ ] backup --verify time, old firmware, new script
- [ ] backup --verify time, this branch flashed
- [ ] restore of the external flash from that backup (writes the flash)
