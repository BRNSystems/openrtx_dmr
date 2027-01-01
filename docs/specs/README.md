<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Feature Specs

One file per feature, written in our own words from the reference projects'
behaviour and the hardware documents ([../references.md](../references.md),
[../hardware-facts.md](../hardware-facts.md)). No code excerpts. An
implementation session works from these files, the chip documents and the
OpenRTX architecture, **without opening the reference repos**.

Every spec has the same sections: Behaviour, Interfaces, Hardware facts,
Edge cases, Tests, Isolation (build flag, module, commits), Open.

Isolation rule for all features: one `CONFIG_` flag per feature in the
target's `hwconfig.h`, the feature in its own module (`openrtx/src/...` or
`platform/drivers/...`), and one commit per layer (protocol or core, rtx,
driver, ui, host link, docs), so a feature can be switched off or reverted
alone.

How to use the features is in the [user guide](../guide/README.md), and how far each
was tested in its [list of features](../guide/features.md). A spec tells
how a feature was meant and built; when it and the code disagree, the code is
right.

## Voice and FM

| Spec | About | Milestone |
|---|---|---|
| [rssi-squelch-dbm.md](rssi-squelch-dbm.md) | signal and squelch in dBm | M3 |
| [noise-squelch.md](noise-squelch.md) | squelch by noise | later |
| [dcs.md](dcs.md) | DCS tones | M3 |
| [dcs-search.md](dcs-search.md) | tone search for DCS | later |
| [tone-tail.md](tone-tail.md) | tone tail | M3 |
| [roger-beep.md](roger-beep.md) | roger beep | later |
| [selcall.md](selcall.md) | 5-tone IDs | later |
| [msk-id.md](msk-id.md) | MDC1200 and FleetSync IDs | later |
| [fm-everyday.md](fm-everyday.md) | busy channel, DIRECT and REVERSE, battery beep | later |
| [dtmf-keys.md](dtmf-keys.md) | DTMF typed while transmitting | later |
| [mic-vox.md](mic-vox.md) | VOX on the microphone | later |
| [mic-comp.md](mic-comp.md) | Compressor of the microphone | later |
| [lone-worker.md](lone-worker.md) | Lone worker timer | later |
| [repeater-shift.md](repeater-shift.md) | repeater shift and band plan | M12 |
| [tx-status.md](tx-status.md) | line shown while transmitting, TX timer | M12 |
| [freq-trim.md](freq-trim.md) | correction of the reference oscillator | later |
| [tx-lock.md](tx-lock.md) | receive only, whatever asks to transmit | later |
| [auto-tx.md](auto-tx.md) | most automatic transmissions in a minute and an hour | later |
| [tx-power-low.md](tx-power-low.md) | power below 50 mW | later |

## Digital modes

| Spec | About | Milestone |
|---|---|---|
| [dmr-calls.md](dmr-calls.md) | whom PTT calls, busy channel, tones | later |
| [dmr-extras.md](dmr-extras.md) | alias, call alert, radio check, emergency, CC finder | later |
| [m17-extras.md](m17-extras.md) | M17 destinations, BERT, busy wait | M13 |
| [m17-fast.md](m17-fast.md) | fast M17 packets, experimental | after 6b, experimental |
| [digital-on-stock.md](digital-on-stock.md) | M17 and YSF without the modification, off | M9 |
| [hrc6000-symbol-tx.md](hrc6000-symbol-tx.md) | sending symbols with the radio's modem | M8 |
| [hrc6000-fm-copy.md](hrc6000-fm-copy.md) | FM reception by the radio's modem | M8 |
| [stock-rx-tap.md](stock-rx-tap.md) | received audio on unmodified radios | M7 |
| [nxdn.md](nxdn.md) | NXDN voice, both ways | 11c |
| [dstar.md](dstar.md) | D-STAR voice, both ways | M14 |
| [p25.md](p25.md) | P25 phase 1: who calls, no voice | 11c |
| [dmr-sfr.md](dmr-sfr.md) | DMR repeater on one frequency, **not built**: why | 11c |
| [all-modes.md](all-modes.md) | any mode received on a channel | 11c |
| [aes256.md](aes256.md) | AES-256 voice, **not built** | experimental |

## Data, messages, network

| Spec | About | Milestone |
|---|---|---|
| [aprs-mice.md](aprs-mice.md) | APRS Mic-E and telemetry | later |
| [packet-4800.md](packet-4800.md) | packet at 4800 baud, IL2P over FSK | later |
| [aprs-fec.md](aprs-fec.md) | APRS with error correction: FX.25, IL2P | later |
| [radiosonde.md](radiosonde.md) | Weather balloons, RS41 and DFM, receive | later |
| [ook-rx.md](ook-rx.md) | Keyed remotes and sensors, 433 MHz, receive | 10f |
| [beacon-406.md](beacon-406.md) | 406 MHz distress beacons, receive | later |
| [flex.md](flex.md) | FLEX pagers, receive | later |
| [marine.md](marine.md) | Ships: DSC calls and ATIS, received in FM | later |
| [weather-alerts.md](weather-alerts.md) | Weather alerts of the US (SAME), received in FM | later |
| [ysf-dgid.md](ysf-dgid.md) | System Fusion: DG-ID, station a call comes through | later |
| [dmr-voice-level.md](dmr-voice-level.md) | gain of received DMR voices | later |
| [dmr-roaming.md](dmr-roaming.md) | from one DMR repeater to the next | later |
| [message-delivery.md](message-delivery.md) | confirmed texts and their repeats, DMR and APRS | later |
| [message-notice.md](message-notice.md) | the box and the tone of a message received | later |
| [aprs-auto.md](aprs-auto.md) | APRS acknowledgements, SOS, beacons in the APRS mode | later |
| [aprs-beacons.md](aprs-beacons.md) | APRS beacons: speed, turns, text, from other modes | later |
| [kiss-tnc.md](kiss-tnc.md) | KISS for APRS programs | later |
| [mmdvm.md](mmdvm.md) | Modem of a hotspot program: System Fusion and D-STAR | later |
| [aprs-igate.md](aprs-igate.md) | APRS iGate on the PC | later |
| [sstv-rx.md](sstv-rx.md) | SSTV reception | M10 |
| [sstv-save.md](sstv-save.md) | saving SSTV pictures | M10 follow-up |
| [converter.md](converter.md) | frequencies shown with the offset of a converter | 11b |
| [rx-filter.md](rx-filter.md) | equalizer and tone notch for received audio | 11b |
| [rigctld.md](rigctld.md) | control from programs that use rigctld | 11b |
| [mesh-messaging.md](mesh-messaging.md) | mesh texts over M17 | later |
| [message-encryption.md](message-encryption.md) | AES-256 for texts over M17 and DMR | plan 10c |
| [net-addresses.md](net-addresses.md) | radio and PC on one DMR ID, second ID, list of addresses | later |
| [remote-status.md](remote-status.md) | mode, battery and position of an own radio | plan 10c |
| [file-transfer.md](file-transfer.md) | files and zones between radios | plan 6 |
| [ip-over-dmr.md](ip-over-dmr.md) | IP over DMR, tun, USB Network | plan 6b |
| [ip-over-m17.md](ip-over-m17.md) | IP over M17, confirmed packets | after 6b |
| [net-tools.md](net-tools.md) | ping, packets heard | ping and packets heard, plan |
| [net-services.md](net-services.md) | web page, test services, network password, services by radio | later |
| [net-clients.md](net-clients.md) | browser, terminal, IRC, command line, chat room | plan 10i |
| [web-guests.md](web-guests.md) | chat room, board and guests of the web page | later |
| [games.md](games.md) | games, also by radio | plan 10 |

## Finding signals

| Spec | About | Milestone |
|---|---|---|
| [scan.md](scan.md) | scan, scan lists, priority | M4 |
| [dual-watch.md](dual-watch.md) | sides A and B | M5 |
| [band-scope.md](band-scope.md) | band scope, waterfall | M6 |
| [fox-hunt.md](fox-hunt.md) | fox hunt | M6 |
| [satellites.md](satellites.md) | satellite passes, Doppler | later |
| [comfort.md](comfort.md) | battery time, day and night theme, satellites, safe power-on, idle power-off, QR codes, audio spectrum | later |
| [map.md](map.md) | offline map from a file | later |
| [radar.md](radar.md) | APRS stations around the own position | later |
| [position.md](position.md) | fixed position, locator, sunrise and sunset | later |
| [missed-calls.md](missed-calls.md) | list and recordings of calls nobody answered | later |
| [morse-trainer.md](morse-trainer.md) | hear and type Morse letters | later |
| [one-time-codes.md](one-time-codes.md) | login codes by the clock (TOTP), keys unprotected | later |
| [emcom.md](emcom.md) | PACE plan, times to listen, net control list | later |
| [nearest-repeater.md](nearest-repeater.md) | nearest repeaters by GPS | later |

## Files, settings, recorder

| Spec | About | Milestone |
|---|---|---|
| [flash-files.md](flash-files.md) | file system on the flash | M11 |
| [storage-on-fs.md](storage-on-fs.md) | all storage as files | later |
| [power-cut.md](power-cut.md) | files after a power cut, tests | plan 11c |
| [volume.md](volume.md) | finer volume: gains of the audio chip, range of the knob | plan 11c |
| [mtp.md](mtp.md) | USB Files | M11 follow-up |
| [config-files.md](config-files.md) | settings.ini, CSV codeplug | later |
| [settings-candidates.md](settings-candidates.md) | choices made into settings | later |
| [voice-recorder.md](voice-recorder.md) | recorder | later |
| [gateway.md](gateway.md) | text gateway between the modes | plan 10c |
| [parrot.md](parrot.md) | parrot repeater, overs sent again | plan 10c |
| [audio-formats.md](audio-formats.md) | WAV formats | later |
| [audio-rate.md](audio-rate.md) | 8 or 16 kHz | later |
| [voice-data.md](voice-data.md) | voice prompts on the volume | later |
| [read-aloud.md](read-aloud.md) | help pages read aloud | later |
| [log.md](log.md) | text log | M11 |
| [event-log.md](event-log.md) | event log, Last heard | M12 |
| [over-report.md](over-report.md) | length and levels of each over | plan 11c |
| [settings-profiles.md](settings-profiles.md) | the settings under a name | plan 11c |
| [shortcuts.md](shortcuts.md) | what a digit runs | plan 11c |
| [zone-places.md](zone-places.md) | the zone chosen by position | plan 11c |

## Use of the radio

| Spec | About | Milestone |
|---|---|---|
| [menus.md](menus.md) | layout of the menus | later |
| [channel-tools.md](channel-tools.md) | save the VFO as a channel, find by name, channel by number, timeslot of a contact | later |
| [home-screen.md](home-screen.md) | large main screen, boot screen | later |
| [tools.md](tools.md) | calculator, ciphers, formulas | later |
| [automation.md](automation.md) | scripts on the radio | scripts on the radio |
| [standby.md](standby.md) | staying on with the knob off | later |
| [demo-files.md](demo-files.md) | scripts, pages and samples to show the radio | demo |
| [key-lock.md](key-lock.md) | key lock | later |
| [tx-everywhere.md](tx-everywhere.md) | transmitting from any screen | later |
| [pin-lock.md](pin-lock.md) | PIN | later |
| [pocsag-copies.md](pocsag-copies.md) | copies of a page shown once | later |
| [blackout.md](blackout.md) | dark LEDs and screen | later |

## PC side, build, faults

| Spec | About | Milestone |
|---|---|---|
| [backup-restore.md](backup-restore.md) | backup and restore | M1 |
| [dfu-entry.md](dfu-entry.md) | entering the bootloader | M1 follow-up |
| [companion-app.md](companion-app.md) | app in the browser | later |
| [diagnostics.md](diagnostics.md) | crash log, stacks | M1 follow-up |
| [size-report.md](size-report.md) | size of the build | M1 |
| [review-fixes.md](review-fixes.md) | faults found in review | M2 |
