<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# USRP test scripts

Scripts of the on-air tests of December 2026 with a USRP B210 and the radio.
They are bench tools, kept as they were: short, hardly tidied, some made for a
single measurement. What is meant to last is in `scripts/sdr_test.py`.

## Setup

The USRP is on another PC, reached by ssh with a key. The radio is at the cable
of this one.

```bash
export USRP_HOST=user@host          # the PC with the USRP
scripts/usrp/deploy.sh              # copies what runs there to ~/openrtx-usrp
scripts/usrp/play.sh en 5 2         # replay en.npy, decode the answer
```

- Recordings are `.npy` files, complex64 at 240 kHz. They are large and not in
  git: they lie in `~/openrtx-usrp` on the USRP PC. `USRP_WORK` is the folder
  for copies and logs here, `build_logs/usrp` if not set.
- Run the Python files from the top of the repository. They need numpy, scipy,
  and some matplotlib or Pillow; the USRP PC needs the Python module of UHD.

## Before transmitting

- Most shell scripts make the SDR or the radio **transmit**. Only on 433.05 to
  434.79 MHz, or 169.4 to 169.475 MHz for VHF, at the lowest power.
- `b210-run` keeps two users of the USRP apart. Port B has the 433 MHz antenna,
  port A one for WiFi: never send 433 MHz on A.

## What is what

| Scripts | Purpose |
|---|---|
| `deploy.sh`, `env.sh`, `b210-run` | setup, shared settings, one user at a time |
| `air.sh`, `cap2.sh`, `vtx.sh`, `survey.sh` | record while the radio sends |
| `txall.sh`, `txall2.sh`, `vall.sh` | the radio sends every mode, on UHF and VHF |
| `play.sh`, `play2.sh`, `hit.sh`, `spyplay.sh`, `reply.sh` | replay a recording, look at the answer |
| `pl.sh`, `rep.sh`, `rptx.sh`, `mrx.sh`, `sdrwav.sh`, `rx.sh`, `rxall.sh`, `save.sh`, `live.sh` | the SDR sends, what the radio makes of it |
| `vrx.sh`, `wrx.sh`, `w2.sh`, `w3.sh`, `sstvrx.sh`, `dcsrx.sh`, `evt.sh`, `one.sh` | the same for VHF, SSTV, DCS, OOK, APRS |
| `eq*.sh`, `aud.sh`, `rec.sh`, `lo.sh`, `sweep.sh`, `dq.sh`, `fl.sh`, `crop.sh` | single measurements |
| `iqtx.py`, `iqplay.py`, `txrx.py`, `txrxiq.py`, `dmrtx.py` | send IQ from the USRP PC |
| `ports.py`, `which.py`, `occ.py` | which port has which antenna, who is on the air |
| `dmrdec.py`, `dsync.py`, `ambechk.py`, `cmp2.py`, `mksym.py`, `mkvoice.py`, `drift.py`, `edge.py` | DMR |
| `m17*.py`, `cmp.py`, `rate.py`, `lf.py`, `ysf*.py` | M17 and Fusion |
| `rtty.py`, `hell.py`, `mdc.py`, `sstvd.py`, `r36.py`, `dec.py`, `steps.py`, `cw_drift.py` | decoders of other modes |
| `dcs.py`, `bursts.py`, `sub*.py`, `sw*.py`, `fmseq.py` | tones and DCS below the voice |
| `gen*.py`, `sstvgen.py`, `sim406.py`, `m17ideal.py`, `lead.py`, `mkrep.py` | make test signals |
| `lvl.py`, `pw.py`, `off.py`, `an.py`, `tl.py`, `car.py`, `weak.py`, `sg.py`, `waveplot.py`, `w2.py`, `grid.py`, `resp.py` | level, offset, spectrum, pictures |
| `shift.py`, `conv.py`, `iq2wav.py` | convert a recording |
| `txwatch.py`, `watch.py`, `rec.py` | the state of the radio meanwhile |

`one.sh` and `rec.sh` end with a small decoder built for that day, which is
lost: they stop there. The test scripts for the pager board are not here.
