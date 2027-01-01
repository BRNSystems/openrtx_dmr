<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later

Written by scripts/settings_doc.py. Do not edit it by hand.
-->

# Settings reference

[Back to the guide](README.md)

This page lists every setting, grouped by its place in the menus. It is made
from the source code by `scripts/settings_doc.py`.

- **Key** is the name in `/config/settings.ini` on the radio and in
  `rtxctl.py config get` and `config set`. **Section** is its section in that
  file.
- **Values**: for a choice, the number is what the file holds and the text is
  what it means. The radio may show a shorter text.
- **Default** is the value after **Settings > Default Settings**.
- The table is for the MD-UV380/UV390 Plus. On the 5 W radios the two highest
  power levels are 4 W and 5 W instead of 5 W and 10 W, and the default of
  `pocsag_tx_shift_100hz` is 0.
- Hold `#` on an entry of a settings menu to read the same text on the radio.

There are 400 settings in use.

- [Settings > Display](#settings--display)
- [Settings > Accessibility](#settings--accessibility)
- [Settings > Radio > USB & screen](#settings--radio--usb--screen)
- [Settings > M17](#settings--m17)
- [Settings > FM](#settings--fm)
- [Settings > Radio > TX & shift](#settings--radio--tx--shift)
- [Settings > Selcall](#settings--selcall)
- [Settings > Security](#settings--security)
- [Settings > APRS > Beacons](#settings--aprs--beacons)
- [Settings > APRS](#settings--aprs)
- [Settings > DMR](#settings--dmr)
- [Settings > Radio > Modem & debug](#settings--radio--modem--debug)
- [Settings > Radio > Scan](#settings--radio--scan)
- [Settings > Radio > Dual watch](#settings--radio--dual-watch)
- [Settings > GPS](#settings--gps)
- [Settings > RTTY](#settings--rtty)
- [Settings > POCSAG](#settings--pocsag)
- [Settings > CW](#settings--cw)
- [Games](#games)
- [Messages](#messages)
- [Settings > Scope & Fox](#settings--scope--fox)
- [Settings > Radio > Logging](#settings--radio--logging)
- [Settings > Recorder](#settings--recorder)
- [Settings > DMR Extras](#settings--dmr-extras)
- [Settings > Radio > File transfer](#settings--radio--file-transfer)
- [Tools > Scripts > Settings](#tools--scripts--settings)
- [Tools > More tools > Settings](#tools--more-tools--settings)
- [Settings > System Fusion](#settings--system-fusion)
- [Settings > OOK Remotes](#settings--ook-remotes)
- [Tools > More tools > Relay](#tools--more-tools--relay)
- [Tools > Status by radio](#tools--status-by-radio)
- [Messages > Settings](#messages--settings)
- [Tools > Web pages](#tools--web-pages)
- [Tools > More tools > Lone worker](#tools--more-tools--lone-worker)
- [Settings > All modes](#settings--all-modes)
- [Settings > NXDN](#settings--nxdn)
- [Settings > D-STAR](#settings--d-star)
- [Set elsewhere](#set-elsewhere)
- [Unused](#unused)

## Settings > Display

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Timer | `display_timer` | ui | 0 = Off<br>1 = 5 s<br>2 = 10 s<br>3 = 15 s<br>4 = 20 s<br>5 = 25 s<br>6 = 30 s<br>7 = 1 min<br>8 = 2 min<br>9 = 3 min<br>10 = 4 min<br>11 = 5 min<br>12 = 15 min<br>13 = 30 min<br>14 = 45 min<br>15 = 1 hour | 6 = 30 s | Backlight off after this long without a key. |
| Battery Icon | `battery_icon` | ui | 0 = Off<br>1 = On | 0 = Off | Battery as an icon instead of a percentage. |
| S-meter S9 | `smeter_scale` | ui | 0 = -73 dBm (HF)<br>1 = -93 dBm (VHF/UHF) | 0 = -73 dBm (HF) | Level the S-meter calls S9. |
| Menu memory | `menu_memory` | ui | 0 = Off<br>1 = On | 1 = On | Going back up a menu returns to the entry it was left from, instead of the top. |
| Text scroll | `text_scroll` | ui | 0 = Page<br>1 = Line<br>2 = Smooth | 0 = Page | How Up and Down move the text in Files > View: by page, by line, or smoothly (held, it keeps gliding). |
| Home screen | `home_screen` | ui | 0 = Normal<br>1 = Frequency<br>2 = Channel | 0 = Normal | What the main screen shows large. Channel is the name of the channel, on a VFO the frequency. During a call both show the caller larger. |
| Boot screen | `boot_screen` | ui | 0 = Logo<br>1 = Callsign<br>2 = Picture | 0 = Logo | What shows at power-on. Callsign shows it large with the DMR ID. Picture shows /config/boot.bmp from the radio's files. Without it, or a callsign, the logo shows. |
| Theme | `theme` | ui | 0 = Default<br>1 = Dark<br>2 = Light<br>3 = Night<br>4 = Mono<br>5 = Custom | 0 = Default | UI colours. Custom uses the colours below; it falls back to Default while its text is too close to its background. Colour screens only. |
| Bg colour | `theme_background` | ui | 0 = Black<br>1 = White<br>2 = Grey<br>3 = Charcoal<br>4 = Light grey<br>5 = Red<br>6 = Dark red<br>7 = Green<br>8 = Lime<br>9 = Dark green<br>10 = Blue<br>11 = Navy<br>12 = Yellow<br>13 = Amber<br>14 = Orange<br>15 = Cyan<br>16 = Magenta<br>17 = Pink | 0 = Black | Custom theme: colour of the screen background, and of the text on the selection bar. |
| Text colour | `theme_text` | ui | as `theme_background` | 1 = White | Custom theme: colour of normal text and lines. |
| Dim colour | `theme_dim` | ui | as `theme_background` | 2 = Grey | Custom theme: colour of greyed-out entries and separators. |
| Accent colour | `theme_accent` | ui | as `theme_background` | 13 = Amber | Custom theme: colour of titles, logo and key labels. |
| Select colour | `theme_highlight` | ui | as `theme_background` | 1 = White | Custom theme: colour of the bar under the selected entry. |
| Warn colour | `theme_warning` | ui | as `theme_background` | 5 = Red | Custom theme: colour of warnings, errors and markers. |
| Bar colour | `theme_bar` | ui | as `theme_background` | 7 = Green | Custom theme: colour of band scope and fox hunt bars. |
| Good colour | `theme_good` | ui | as `theme_background` | 8 = Lime | Custom theme: colour of full battery and the signal level. |
| Grid colour | `theme_grid` | ui | as `theme_background` | 3 = Charcoal | Custom theme: colour of empty cells of the band scope. |
| Battery trim | `battery_trim` | ui | -30 to 30 | 0 | Added to the battery voltage read, in 10 mV steps, so the voltage and the charge match a meter at the battery terminals. |
| Night theme on | `night_mode` | ui | 0 = Off<br>1 = By the clock<br>2 = By the sun | 0 = Off | Changes to the night theme and back by itself: between two hours, or from sunset to sunrise at the position of the GPS or the fixed one. The clock must be set. |
| Night theme | `night_theme` | ui | 0 = Default<br>1 = Dark<br>2 = Light<br>3 = Night<br>4 = Mono<br>5 = Custom | 3 = Night | Colours used at night, when Night theme on is not Off. |
| Night from | `night_from` | ui | 0 to 23 | 21 | Local hour at which the night theme starts. By the sun it counts only without a position. |
| Night to | `night_to` | ui | 0 to 23 | 6 | Local hour at which the night theme ends. By the sun it counts only without a position. |
| Boot time | `boot_time` | ui | 0 = 1 s<br>1 = 2 s<br>2 = 3 s<br>3 = 5 s | 0 = 1 s | How long the boot screen stays. The radio does not receive before it is gone. |

## Settings > Accessibility

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Long press | `long_press` | ui | 0 = 500 ms<br>1 = 700 ms<br>2 = 1000 ms<br>3 = 1500 ms | 1 = 700 ms | How long a key is held for a long press. |
| Macro Latch | `macro_latch` | ui | 0 = Off<br>1 = On | 1 = On | The macro menu (Moni) stays open after Moni is released. |
| Voice | `vp_level` | ui | 0 = None<br>1 = Beep<br>2 = Low<br>3 = Medium<br>4 = High | 0 = None | Voice prompts. |
| Phonetic | `vp_phonetic` | ui | 0 = Off<br>1 = On | 0 = Off | Spell letters phonetically (Alfa, Bravo). |
| Battery beep | `battery_warn` | ui | 0 = Off<br>1 = On | 0 = Off | Two low beeps when the battery reaches 20, 10 and 5 %. |
| F1 short | `key_f1` | ui | 0 = Default<br>1 = None<br>2 = Scan<br>3 = A/B<br>4 = Dual watch<br>5 = Scope<br>6 = Recorder<br>7 = TX power<br>8 = Mode<br>9 = Bandwidth<br>10 = Key lock<br>11 = Macro menu<br>12 = Voice<br>13 = Call alert<br>14 = Radio check<br>15 = Emergency<br>16 = Summary<br>17 = Sql up<br>18 = Sql down<br>19 = Next step<br>20 = APRS emergency<br>21 = DMR listen all | 0 = Default | What a short press of the side button F1 does on the main screens. Default opens Messages, or replays the last voice prompt when voice is on. When F1 long is not Default, the short action runs on release. |
| Channel digits | `channel_digits` | radio | 0 = 2 s<br>1 = 1 s<br>2 = 4 s<br>3 = Enter<br>4 = Off | 0 = 2 s | Digits on the memory screen type the number of a channel: how long after the last one the radio goes there. Enter goes at once. |
| Volume lock | `volume_lock` | radio | 0 to 255 | 0 | On keeps the volume the knob had then; turning the knob changes nothing until it is Off again. volume_lock is the level, 1-255, 0 for the knob. |
| F1 long | `key_f1_long` | ui | as `key_f1` | 0 = Default | What a long press of the side button F1 does on the main screens. Default opens Messages; Summary speaks what is set on the channel. |
| Volume steps | `volume_fine` | radio | 0 = 1.5 dB<br>1 = 0.5 dB | 0 = 1.5 dB | 0.5 dB gives three times the steps, with a second gain of the audio chip. If the volume then goes up and down by turns, take 1.5 dB and tell us. |
| Volume range | `volume_range` | radio | 0 = 91 dB<br>1 = 60 dB<br>2 = 45 dB<br>3 = 30 dB | 0 = 91 dB | From the loudest to the quietest volume. A smaller range is finer to the hand: the loudest stays, the quietest is louder. Fully down is always off. |
| Volume low half | `volume_low` | radio | 0 = As before<br>1 = Reversed | 0 = As before | For when the knob is loud near off and quietest in the middle: Reversed turns the low half of the gains round. |

## Settings > Radio > USB & screen

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Screenshot | `screenshot_key` | ui | 0 = Off<br>1 = Moni+F1 | 1 = Moni+F1 | Keys that save the screen as a BMP in /screens. |
| USB Files End | `usb_files_exit` | storage | 0 = Back<br>1 = PC Close | 0 = Back | USB Files ends with Back on the radio, or when the PC closes the device. |

## Settings > M17

Only in the `_mod` builds, for modified radios.

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Callsign | `callsign` | radio | text, up to 9 characters | `N0CALL` | Your callsign, for M17, APRS, RTTY and CW. |
| CAN | `m17_can` | m17 | 0 to 15 | 0 | Channel access number sent. |
| CAN RX Check | `m17_can_rx` | m17 | 0 = Off<br>1 = On | 0 = Off | Only play calls with your CAN. |
| Meta Txt | `m17_meta_text` | m17 | text, up to 52 characters | `OpenRTX` | Text sent along with M17 voice. |
| Cmd Send | `m17_cmd_send` | m17 | 0 = PTT<br>1 = Now | 0 = PTT | Reflector commands (from Destinations) are sent at the next PTT or at once. |
| Cmd Length | `m17_cmd_length` | m17 | 0 = 6 frames (240 ms)<br>1 = 12 frames (480 ms)<br>2 = 25 frames (1 s) | 1 = 12 frames (480 ms) | Length of a command sent at once. |
| Busy Wait | `m17_busy_wait` | m17 | 0 = Off<br>1 = 2 s<br>2 = 5 s<br>3 = 10 s | 2 = 5 s | Messages wait this long for a free channel. |
| IP Speed | `m17_speed` | m17 | 0 = M17<br>1 = 1.3x<br>2 = 2x<br>3 = 2.6x<br>4 = 3.3x<br>5 = 4x<br>6 = 5x<br>7 = Auto | 0 = M17 | How fast IP packets are sent. All but M17 are of this firmware only: other radios do not read them. Faster ones need a stronger signal. Received at any speed. Auto finds the best one from the answers to confirmed packets. |
| Preamble | `m17_preamble` | m17 | 0 = 160 ms<br>1 = 80 ms<br>2 = 40 ms | 0 = 160 ms | Sent before a packet. A shorter one saves time, but the other radio may miss it. |

## Settings > FM

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Sql hyst. | `sql_hysteresis` | radio | 0 = 1 dB<br>1 = 2 dB<br>2 = 3 dB<br>3 = 4 dB | 0 = 1 dB | The squelch opens this much above its level and closes this much below it. |
| VOX (TX) | `vox_level` | radio | 0 to 9 | 0 | In FM, speech transmits without the PTT: 0 off, 1 loud speech only, 9 the quietest. The radio listens only while nothing is received and its speaker is silent. The start of the first word is not sent. An over ends at the TX timer, or after 3 minutes when the timer is off. |
| VOX hang | `vox_hang` | radio | 0 = 0.5 s<br>1 = 1 s<br>2 = 2 s<br>3 = 3 s | 1 = 1 s | How long it is quiet before an over started by VOX ends. |
| DTMF keys | `dtmf_keys` | fm | 0 = 0-9 and \*<br>1 = 0-9, \* and #<br>2 = Off | 0 = 0-9 and \* | In FM, the keys pressed on the main screens while transmitting are sent as DTMF tones instead of the microphone. The # key sends the tone burst, or DTMF too. |
| When busy | `fm_admit` | fm | 0 = Always send<br>1 = Not on signal<br>2 = Only on RX tone | 0 = Always send | When PTT is refused in FM: never, while the squelch is open, or then only if the signal does not have the RX tone. Press PTT again once the channel is free. |
| Mic gain | `fm_mic_gain_db` | fm | -12 to 12, in steps of 3 | -3 | FM microphone gain, dB. |
| Search sets | `tone_search_tx` | radio | 0 = RX tone<br>1 = RX and TX | 0 = RX tone | Tone search: the tone found becomes the RX tone, or the RX and TX tones. |
| Sql type | `sql_mode` | radio | 0 = RSSI<br>1 = Noise<br>2 = Both | 0 = RSSI | What opens the squelch: the signal strength, how quiet the received audio is, or both. |
| Noise sql | `noise_sql` | radio | 1 to 21 | 10 | Noise squelch level: 1 opens on almost anything, 21 only on a clean signal. |
| Tone tail | `tone_tail` | fm | 0 = Off<br>1 = On<br>2 = 120 degrees<br>3 = 180 degrees | 0 = Off | At PTT release, keep the carrier without CTCSS (or with the DCS turn-off code) so the receiver squelch closes without a noise burst. 120 or 180 degrees: the CTCSS tone stays, turned by that much, which many radios close on faster. |
| Tail time | `tone_tail_ms` | fm | 50 to 1000, in steps of 50 | 200 | Length of the tone tail, ms. |
| DCS tail | `tone_tail_dcs` | fm | 0 = Turn-off (134.4 Hz)<br>1 = No code | 0 = Turn-off (134.4 Hz) | What the tail sends on a DCS channel. |
| Roger beep | `roger_beep` | fm | 0 = Off<br>1 = Beep<br>2 = High-low<br>3 = Rising<br>4 = K<br>5 = Chirp | 0 = Off | Tone pattern sent at PTT release, before the tone tail; PTT again cuts it. |
| Search for | `tone_search_kind` | radio | 0 = All<br>1 = CTCSS<br>2 = DCS | 0 = All | What Tone search looks for. A DCS sweep is slow, about 1.5 minutes. |
| Sql step | `sql_step` | radio | 0 = 1 dB<br>1 = 3 dB<br>2 = 6 dB | 0 = 1 dB | How far one press of Moni+Up or Down moves the squelch. |
| Auto margin | `sql_auto_margin` | radio | 0 = 3 dB<br>1 = 6 dB<br>2 = 10 dB | 1 = 6 dB | Settings > FM > Auto sql listens for a second and puts the squelch this far above the loudest noise it heard. |
| USB TX | `usb_sound_tx` | storage | 0 = Off<br>1 = PTT<br>2 = Auto | 0 = Off | In FM, while the PC plays on the USB sound card, PTT sends its audio instead of the microphone. Auto also keys the transmitter while the PC's audio is above -40 dBFS, and lets go after the quiet of USB VOX. An auto over ends at the TX timer, or after 3 minutes when the timer is off; it keys again only after the audio went quiet. |
| USB VOX | `usb_vox_hang` | storage | 1 to 30 | 5 | How long the PC's audio is quiet before USB TX Auto stops transmitting, in steps of 0.1 s. Short for packet modes, long for voice. |
| USB spk | `usb_sound_spk` | storage | 0 = Off<br>1 = On | 0 = Off | While the PC plays on the USB sound card and the radio receives, its audio comes out of the speaker. A received signal, a voice prompt or a playback takes the speaker over; nothing plays during TX. |
| USB 48k | `usb_sound_48k` | storage | 0 = Off<br>1 = On | 0 = Off | The USB sound card runs at the rate the audio runs at, 8 kHz here (or the recorder's rate), so the radio resamples nothing. 48k shows 48 kHz both ways, for PC software that will not take another rate. A change reconnects the USB port. |
| USB sound | `usb_sound` | storage | 0 = Off<br>1 = Radio<br>2 = Mic | 1 = Radio | A USB sound card next to the serial port, for fldigi, WSJT-X or Direwolf. It records the received audio or the microphone. On a change the USB port reconnects, so the serial port closes for a moment. |

## Settings > Radio > TX & shift

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| TX Power Level | `tx_power_level` | radio | 0 = 50mW<br>1 = 250mW<br>2 = 500mW<br>3 = 750mW<br>4 = 1W<br>5 = 2W<br>6 = 3W<br>7 = 5W<br>8 = 10W<br>9 = +W-<br>10 = 25mW<br>11 = 10mW<br>12 = 5mW<br>13 = 1mW<br>14 = Min | 4 = 1W | Power of every transmission. The radio lists them from Min up, Custom APC last; the levels below 50 mW are estimates (see tx_low_trim). |
| Custom APC | `tx_power_custom` | radio | 0 to 4095 | 4095 | Power-control DAC value used by the last power level (+W-). |
| Pulse PA Hold | `pulse_pa_hold` | radio | 0 = Off<br>1 = On | 0 = Off | OOK and CW: the PA stays on and only the power control is keyed. |
| Pulse PA Lead | `pulse_pa_lead_ms` | radio | 0 to 5000, in steps of 100 | 0 | OOK and CW: time from TX start to the first pulse, ms. |
| Shift Region | `bandplan_region` | radio | 0 = Region 1 (Europe, Africa)<br>1 = Region 2 (Americas)<br>2 = Region 3 (Asia) | 0 = Region 1 (Europe, Africa) | IARU region of the band plan used by Auto Shift. |
| Auto Shift | `shift_auto` | radio | 0 = Off<br>1 = On | 0 = Off | In VFO mode, set the repeater shift from the band plan. |
| TX Status | `tx_status` | radio | 0 = Off<br>1 = On | 1 = On | Status line with power and battery while transmitting. |
| TX Timer | `tx_timer` | radio | 0 = Off<br>1 = 0:30<br>2 = 1:00<br>3 = 2:00<br>4 = 3:00<br>5 = 5:00 | 0 = Off | Transmit time limit, shown as a bar. |
| Timer ends TX | `tx_timer_end` | radio | 0 = Shown only<br>1 = Ends TX | 0 = Shown only | The TX timer ends an FM transmission when it runs out, or is only shown. A TX latched by PTT toggle always ends, at 3:00 with the timer Off. |
| Timer alert | `tot_alert` | radio | 0 = Off<br>1 = 10 s before<br>2 = 30 s before | 0 = Off | Beep before the TX timer runs out. |
| PTT toggle | `ptt_toggle` | radio | 0 = Off<br>1 = On | 0 = Off | FM: a short PTT press keeps transmitting and the next press ends it; a long press transmits while held. |
| PTT in menus | `tx_in_menus` | radio | 0 = Off<br>1 = On | 0 = Off | On: the PTT, also that of the PC and VOX, transmits from every screen, on the channel of the main screen. Not with the PIN or Lock PTT on. Off: only from the main screens. |
| TX without PTT | `tx_own` | radio | 0 = Main screen<br>1 = Any screen<br>2 = Also when dark | 0 = Main screen | Where the radio may send what no PTT started: messages, answers, beacons, files, scripts. Any screen: also in menus and with locked keys. Also when dark: it then TRANSMITS IN THE DARK too, whatever Stay on, TX is set to. Each of them still has to be on. |
| Low pwr trim | `tx_low_trim` | radio | -8 to 8 | 0 | Power-control steps added to the 25, 10, 5 and 1 mW levels, which are estimates: raise it if they measure low, lower it if high. |
| Frequency trim | `freq_trim` | radio | -100 to 100 | 0 | Correction of the frequency of the radio, receiving and transmitting: raise it if the radio is low. A step is 43 Hz at 433 MHz. |
| Mic compressor | `mic_comp` | radio | 0 = Off<br>1 = Light<br>2 = Medium<br>3 = Strong | 0 = Off | Raise a quiet voice and lower a loud one before it is sent, in FM, M17, DMR and Fusion. Noise in the pauses is not raised. |

## Settings > Selcall

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Standard | `selcall_std` | fm | 0 = Off<br>1 = ZVEI1<br>2 = CCIR<br>3 = EEA | 0 = Off | 5-tone standard of the IDs sent and shown in FM. |
| Send at | `selcall_when` | fm | 0 = PTT press<br>1 = PTT release<br>2 = Both<br>3 = Never | 0 = PTT press | When the ID goes out: before the microphone at PTT press, or at release before the roger beep. |
| Data IDs | `fm_data_id` | fm | 0 = Off<br>1 = MDC1200<br>2 = FleetSync<br>3 = Both | 0 = Off | Show the ID a station sends in FM as a short burst of data, on the main screen and in the log: MDC1200 of Motorola, FleetSync of Kenwood. Takes memory while in FM. |
| Send MDC1200 | `mdc_tx` | fm | 0 = Off<br>1 = PTT press<br>2 = PTT release<br>3 = Both | 0 = Off | Send the own MDC1200 ID in FM, a short burst of data at PTT press, at release, or both. The microphone then goes through the processor, as with FM TX audio of the recorder. |
| MDC1200 ID | `mdc_id` | fm | 4 digits | empty | Own MDC1200 unit ID, four digits; nothing is sent without one or with 0000. |
| MDC1200 delay | `mdc_delay` | fm | 0 = 100 ms<br>1 = 200 ms<br>2 = 400 ms<br>3 = 800 ms | 0 = 100 ms | Silence before the ID at PTT press, for the receivers and repeaters to open. |
| Warnings | `same_rx` | radio | 0 = Off<br>1 = Warnings<br>2 = All | 0 = Off | FM: show the warnings that a station sends as data before it reads them (US), as a message. All: with the ones that are only a test. Takes memory while in FM. |
| Show DTMF | `dtmf_rx` | fm | 0 = Off<br>1 = On | 0 = Off | FM: show the DTMF digits received on the main screen and in the log. Takes about 8 KB of memory while in FM. |
| Code squelch | `code_sql` | fm | 0 = Off<br>1 = 5-tone ID<br>2 = DTMF code | 0 = Off | FM: the speaker stays silent until a station sends this: the own 5-tone ID (Standard has to be set), or the DTMF code. Your own PTT opens it too. |
| Stays open | `code_sql_hold` | fm | 0 = 10 s<br>1 = 30 s<br>2 = 1 min<br>3 = 5 min | 1 = 30 s | Code squelch: silent again after this time without a signal. |
| Beep when called | `code_sql_beep` | fm | 0 = Off<br>1 = On | 1 = On | Code squelch: beeps when the code opens it. |
| DTMF code | `dtmf_code` | fm | text, up to 8 characters | empty | Code squelch: up to 8 of 0-9, A-D, \* and #. It may come after other digits. Without one, or with other characters, nothing opens the squelch. |
| Ships | `marine_rx` | radio | 0 = Off<br>1 = DSC<br>2 = ATIS<br>3 = Both | 0 = Off | FM: show the data that ships send. DSC: calls and distress alerts of channel 70, 156.525 MHz, as messages. ATIS: the number of a ship on inland waters after it spoke. Takes memory while in FM. |
| Show callers | `selcall_rx` | fm | 0 = Off<br>1 = On | 0 = Off | Show the 5-tone ID a station sends in FM on the main screen and in the log. Takes about 8 KB of memory while in FM. |
| ID | `selcall_id` | fm | 5 digits | `00000` | Own 5-tone ID, five digits; a digit equal to the one before is sent as the repeat tone. |
| Warn counties | `same_places` | radio | text, up to 30 characters | empty | Only warnings for these counties: five digits each, the state and the county (FIPS), such as 39173, one after the other. 39000 is the whole state. Empty: all. Warnings for the whole country, and those received badly, always count. |
| Warn sound | `same_sound` | radio | 0 = Off<br>1 = Beeps<br>2 = Siren 10 s | 1 = Beeps | Sound for a warning that is shown, with the volume of the beeps. |

## Settings > Security

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| PIN | `pin` | ui | 4 to 8 digits | empty | Asked at power-on, 4 to 8 digits; empty for none. Not security: settings.ini holds it, and the host link clears it. |
| Blackout | `blackout` | ui | 0 = Off<br>1 = LEDs<br>2 = LEDs and screen<br>3 = Everything | 0 = Off | Keeps the TX and RX LEDs dark; with Screen, receiving and transmitting no longer light the backlight either. Keys still do. Everything: 30 s after the last key the radio is dark, silent and without keys, but on. Hold the menu key 2 s to use it again. |
| Auto key lock | `auto_lock` | ui | 0 = Off<br>1 = 10 s<br>2 = 30 s<br>3 = 1 min<br>4 = 5 min | 0 = Off | Locks the keys on the main screens this long after the last key or PTT. The side key and 9 unlock them. |
| Receive only | `tx_lock` | radio | 0 = Off<br>1 = On | 0 = Off | On: the radio transmits nothing, whatever asks for it: PTT, answers, beacons, PC, scripts, network. Only the keys of the radio switch it off again. |
| Auto TX, minute | `auto_tx_minute` | radio | 0 = No limit<br>1 = 2<br>2 = 5<br>3 = 10<br>4 = 20<br>5 = 30 | 3 = 10 | How often in a minute the radio transmits by itself at most, all functions together: beacons, acknowledgements, answers to a ping, digipeater, mesh, parrot, gateway. More is not sent. |
| Auto TX, hour | `auto_tx_hour` | radio | 0 = No limit<br>1 = 10<br>2 = 30<br>3 = 60<br>4 = 120<br>5 = 300 | 4 = 120 | The same for an hour. Not counted: what you, the PC or a script send, the SOS beacon, and file transfers and network services, which have limits of their own. |
| Lock PTT | `lock_ptt` | ui | 0 = Off<br>1 = On | 0 = Off | On: while the keys are locked the radio does not transmit, beacons and answers included, if TX without PTT is Main screen. Off: the PTT works with locked keys. |
| Knob off | `standby` | radio | 0 = Power off<br>1 = Stay on | 0 = Power off | With the volume knob off the radio is off, or stays on: dark, silent and without keys, while receive, scan and recording go on. The battery level is not shown then. |
| Stay on for | `standby_time` | radio | 0 = 1 h<br>1 = 4 h<br>2 = 12 h<br>3 = 24 h | 1 = 4 h | The radio goes off after this long with the knob off. |
| Stay on, TX | `standby_tx` | radio | 0 = Off<br>1 = On<br>2 = Answers | 0 = Off | What the radio may transmit with the knob off or dark. Answers: only answers to what it receives, no beacons and no PTT. See also TX without PTT. |
| When dark, do | `standby_start` | radio | 0 = Nothing<br>1 = Scan<br>2 = Dual watch<br>3 = Script | 0 = Nothing | What the radio starts as it goes dark or the knob is off, and ends after. Scan and dual watch only from the main screen. Script: the one with the name dark. |
| PIN after dark | `standby_pin` | radio | 0 = Off<br>1 = On | 0 = Off | The radio asks for the PIN after it was dark or the knob off, not only at power on. |
| Battery save | `rx_save` | radio | 0 = Off<br>1 = When dark<br>2 = Always | 0 = Off | On a channel quiet for 5 s the receiver is off, and on for a moment every off time to look for a signal above the squelch. The start of a call or a short message may be lost. |
| Off time | `rx_save_sleep` | radio | 0 = 0.2 s<br>1 = 0.5 s<br>2 = 1 s<br>3 = 2 s | 0 = 0.2 s | How long the receiver is off each time. More time saves more battery, but more of a call may be lost. |
| Safe power on | `safe_start` | radio | 0 = Off<br>1 = No TX<br>2 = Quiet<br>3 = Both | 0 = Off | For a while after power on. No TX: only the PTT key transmits; no beacons, answers, messages, VOX or PC. Quiet: the volume is limited. The PTT key ends it. |
| Safe for | `safe_start_time` | radio | 0 = 10 s<br>1 = 30 s<br>2 = 1 min<br>3 = 2 min<br>4 = 5 min | 1 = 30 s | How long the safe power on lasts. |
| Safe volume | `safe_start_volume` | radio | 0 = 10 %<br>1 = 25 %<br>2 = 50 % | 1 = 25 % | Highest volume while the safe power on is quiet. The volume lock is not limited. |
| Off when idle | `idle_off` | radio | 0 = Off<br>1 = 10 min<br>2 = 30 min<br>3 = 1 h<br>4 = 2 h<br>5 = 4 h<br>6 = 8 h | 0 = Off | The radio goes off after this long without a key, the PTT, the volume knob, a transmission or the PC. A beep and a line on the screen come one minute before. If it starts again by itself, this radio cannot do it: choose Off. |
| Signals count | `idle_off_rx` | radio | 0 = Off<br>1 = On | 1 = On | A signal received keeps the radio on too, as a key does. |

## Settings > APRS > Beacons

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Beacon | `aprs_beacon` | aprs | 0 = Off<br>1 = 1 min<br>2 = 2 min<br>3 = 5 min<br>4 = 10 min<br>5 = 15 min<br>6 = 30 min<br>7 = 60 min | 0 = Off | Send the position by itself after this time, in the APRS mode or on the frequency for other modes. Needs a GPS fix. Transmits without PTT, on a quiet channel. |
| After move | `aprs_move` | aprs | 0 = Off<br>1 = 100<br>2 = 200<br>3 = 300<br>4 = 500<br>5 = 1000<br>6 = 2000<br>7 = 3000 | 0 = Off | Send the position by itself when this far from the last one, in meter, not more than every 30 s. Transmits without PTT. |
| By speed | `aprs_smart` | aprs | 0 = Off<br>1 = On foot<br>2 = Bicycle<br>3 = Car | 0 = Off | The faster you move, the more often the position is sent, and at a turn too. It replaces Beacon. Transmits without PTT. |
| When slow | `aprs_slow` | aprs | 0 = 5 min<br>1 = 10 min<br>2 = 15 min<br>3 = 20 min<br>4 = 30 min<br>5 = 60 min | 4 = 30 min | By speed: time between two beacons at a low speed or standing. |
| When fast | `aprs_fast` | aprs | 0 = 30 s<br>1 = 1 min<br>2 = 2 min<br>3 = 3 min<br>4 = 5 min | 2 = 2 min | By speed: time between two beacons at a high speed. |
| Rarer standing | `aprs_decay` | aprs | 0 = Off<br>1 = On | 0 = Off | Where you stay within 100 m, the time to the next beacon doubles each time, up to an hour. |
| Symbol | `aprs_symbol` | aprs | text, up to 2 characters | `/>` | How maps show you: the table, / or a backslash or an overlay 0-9 A-Z, and the code. /> is a car, /[ a person, /b a bicycle. |
| Comment | `aprs_comment` | aprs | text, up to 27 characters | empty | Text sent with your position, 27 characters. |
| Send also | `aprs_data` | aprs | 0 = Nothing<br>1 = Course<br>2 = Altitude<br>3 = Both | 3 = Both | What the GPS gives and goes with the position: course and speed while moving, the altitude. |
| Frequency | `aprs_frequency` | aprs | 0 to 4294967295 | 0 | Beacons from other modes than APRS go out here, in Hz: the radio changes there for a moment and comes back. 0: beacons in the APRS mode only, on its channel. |
| TX power | `aprs_power` | aprs | 0 = As set<br>1 = 50mW<br>2 = 250mW<br>3 = 500mW<br>4 = 750mW<br>5 = 1W<br>6 = 2W<br>7 = 3W<br>8 = 5W<br>9 = 10W<br>10 = +W-<br>11 = 25mW<br>12 = 10mW<br>13 = 5mW<br>14 = 1mW<br>15 = Min | 0 = As set | Power of the beacons from other modes. As set: the power of the channel in use. |
| Width | `aprs_wide` | aprs | 0 = 12.5 kHz<br>1 = 25 kHz | 0 = 12.5 kHz | Bandwidth of the beacons from other modes. |

## Settings > APRS

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Acknowledge | `aprs_ack` | aprs | 0 = Off<br>1 = On | 0 = Off | APRS mode: answer a message to your callsign that asks for it. Transmits without PTT. |
| Path | `aprs_path` | aprs | 0 = Direct<br>1 = WIDE1-1<br>2 = WIDE1-1, WIDE2-1 | 0 = Direct | Which digipeater relays the beacons and answers. |
| SSID | `aprs_ssid` | aprs | 0 = In callsign<br>1 = 0<br>2 = 1<br>3 = 2<br>4 = 3<br>5 = 4<br>6 = 5<br>7 = 6<br>8 = 7<br>9 = 8<br>10 = 9<br>11 = 10<br>12 = 11<br>13 = 12<br>14 = 13<br>15 = 14<br>16 = 15 | 0 = In callsign | Number after your callsign in APRS. In callsign: as you wrote it there, none if you did not. |
| Digipeater | `aprs_digi` | aprs | 0 = Off<br>1 = Fill-in<br>2 = WIDE | 0 = Off | APRS mode: repeat received frames whose path asks for it. Fill-in repeats WIDE1-1, WIDE also WIDE2-N. Transmits without PTT. |
| Error correction | `aprs_fec` | aprs | 0 = Off<br>1 = For all<br>2 = Short | 0 = Off | Send APRS with error correction. For all: every receiver can read it. Short: only receivers that know this correction can. Both are always received. |
| Speed | `aprs_4800` | aprs | 0 = 1200 baud<br>1 = 4800 baud | 0 = 1200 baud | Fast is 4800 baud FSK with error correction (IL2P), for links between stations set to it. Nothing else is then heard or sent in the APRS mode. Needs the audio modification. |
| KISS TX | `kiss_tx` | radio | 0 = Off<br>1 = On | 0 = Off | Transmit the AX.25 frames a PC program (Direwolf, Xastir, APRSdroid) sends through rtxctl.py kiss, or straight with KISS serial. Received frames reach the PC whatever this says. Needs the APRS mode. |
| KISS serial | `kiss_serial` | radio | 0 = Off<br>1 = On | 0 = Off | A KISS program (Direwolf, Xastir) may open the USB serial port of the radio itself. rtxctl.py works as before. |

## Settings > DMR

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| DMR ID | `dmr_id` | dmr | 0 to 16777215 | 0 | Your DMR ID, 0 when not set. |
| TG filter | `dmr_tg_filter` | dmr | 0 = None (all)<br>1 = TG+RXG (talkgroup and RX group)<br>2 = TG only | 1 = TG+RXG (talkgroup and RX group) | Which calls are heard. |
| Any CC | `dmr_cc_any` | dmr | 0 = Off<br>1 = On | 0 = Off | Receive any colour code. |
| Mic gain | `dmr_mic_gain` | dmr | 0 to 15 | 5 | DMR microphone gain step, 3 dB each. |
| TX shift | `dmr_tx_shift_100hz` | dmr | -50 to 50 | 30 | Frequency correction of DMR TX, 100 Hz units. |

## Settings > Radio > Modem & debug

The entries that start with Dbg are hidden, except in builds with the experimental `CONFIG_M17_CHIP` or `CONFIG_YSF_CHIP` option. The M17 and YSF entries need a `_mod` build.

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| DMR Deviation | `dmr_deviation_hz` | dmr | 1000 to 4000 | 1944 | Deviation of the outer DMR symbols, Hz. |
| M17 Deviation | `m17_deviation_hz` | m17 | 1000 to 4000 | 2400 | Deviation of the outer M17 symbols, Hz. |
| YSF Deviation | `ysf_deviation_hz` | ysf | 1000 to 4000 | 2700 | Deviation of the outer YSF symbols, Hz. |
| YSF Preamble | `ysf_preamble` | ysf | 1 to 8 | 2 | Frames sent before the header. |
| Dbg Modem Path | `chip_path` | modem | 0 = MCU<br>1 = Chip | 0 = MCU | M17 and YSF through the MCU or the radio's own modem chip. |
| Dbg RX Inv VHF | `chip_rx_invert_vhf` | modem | 0 = Off<br>1 = On | 0 = Off | Invert the modem chip's received symbols on VHF. |
| Dbg RX Inv UHF | `chip_rx_invert_uhf` | modem | 0 = Off<br>1 = On | 0 = Off | Invert the modem chip's received symbols on UHF. |
| Dbg TX Invert | `chip_tx_invert` | modem | 0 = Off<br>1 = On | 0 = Off | Invert the symbols sent to the modem chip. |
| Dbg RX Gain | `chip_rx_gain` | modem | 1 to 7 | 3 | Modem chip RX gain, x1 to x7. |
| Dbg Idle Syms | `chip_idle` | modem | 0 = +1 -1<br>1 = +1<br>2 = -1<br>3 = +3 -3 | 0 = +1 -1 | Symbols the modem chip sends while idle. |
| Dbg Dibits | `chip_dibits` | modem | 0 = ETSI<br>1 = Binary<br>2 = Gray<br>3 = Swapped | 0 = ETSI | Bit order of the modem chip's symbols. |
| Dbg IRQ Timeout | `chip_timeout` | modem | 0 = 200 ms<br>1 = 100 ms<br>2 = 400 ms<br>3 = 800 ms | 0 = 200 ms | Modem chip stall time. |

## Settings > Radio > Scan

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Scan resume | `scan_resume` | scan | 0 = Carrier (when it drops)<br>1 = Time (after dwell)<br>2 = Never | 0 = Carrier (when it drops) | When the scan moves on from a busy channel. |
| Scan PTT | `scan_ptt` | scan | 0 = Start<br>1 = Stay | 0 = Start | PTT during a scan transmits on the start channel or stays where it stopped. |
| Scan list | `scan_list_off` | scan | 0 = Use<br>1 = Off | 0 = Use | A channel scan goes through the scan list of the channel, if it has one with channels, or always through the zone. |
| Scan delete | `scan_delete` | scan | 0 = This scan<br>1 = Power off | 0 = This scan | How long a channel deleted during a scan is left out. |
| Prio. on stop | `scan_priority_on_stop` | scan | 0 = No<br>1 = Yes | 1 = Yes | Also look at the priority channel while stopped. |
| Scan hang | `scan_hang_100ms` | scan | 5 to 100 | 20 | Wait after the carrier drops, 100 ms units. |
| Scan dwell | `scan_dwell_100ms` | scan | 10 to 250 | 50 | Time on a busy channel with Resume = Time, 100 ms units. |
| Scan low | `scan_lower_hz` | scan | 0 to 4294967295 | 0 | VFO scan lower edge, Hz; 0: the band edge. |
| Scan high | `scan_upper_hz` | scan | 0 to 4294967295 | 0 | VFO scan upper edge, Hz; 0: the band edge. |
| Scan prio. | `scan_priority` | scan | 0 to 65535 | 0 | Priority channel number, 0 for none. |
| Prio. time | `scan_priority_time_s` | scan | 1 to 30 | 2 | Seconds between looks at the priority channel. |
| Scan guard | `scan_guard_10ms` | scan | 2 to 30 | 9 | Activity ignored after a retune, 10 ms units. |
| Listen FM | `scan_listen_fm_10ms` | scan | 2 to 100 | 6 | Time to detect an FM carrier, 10 ms units. |
| Listen tone | `scan_listen_tone_10ms` | scan | 2 to 100 | 25 | Time to detect a CTCSS/DCS tone, 10 ms units. |
| Listen DMR | `scan_listen_dmr_10ms` | scan | 2 to 100 | 36 | Time to detect DMR, 10 ms units. |
| Listen M17 | `scan_listen_m17_10ms` | scan | 2 to 100 | 16 | Time to detect M17, 10 ms units. |
| Listen YSF | `scan_listen_ysf_10ms` | scan | 2 to 100 | 20 | Time to detect YSF, 10 ms units. |

## Settings > Radio > Dual watch

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Dual watch | `dual_watch` | dual | 0 = Off<br>1 = On | 0 = Off | Watch side B while on side A. |
| DW mode | `dual_mode` | dual | 0 = Switch (listen there)<br>1 = Stay (alert only) | 0 = Switch (listen there) | On a signal on the other side. |
| DW quiet | `dual_quiet_100ms` | dual | 5 to 100 | 30 | Home must be quiet this long before a peek, 100 ms units. |
| DW interval | `dual_interval_100ms` | dual | 5 to 100 | 15 | Time between peeks, 100 ms units. |
| DW hold | `dual_hang_100ms` | dual | 5 to 100 | 20 | Stay after the signal ends, 100 ms units. |
| DW settle | `dual_guard_10ms` | dual | 3 to 50 | 9 | Settling after a retune, 10 ms units. |
| DW alert | `dual_alert` | dual | 0 = Once<br>1 = Every<br>2 = Never | 0 = Once | Beep on activity. |
| DW PTT | `dual_ptt` | dual | 0 = Shown<br>1 = Heard | 0 = Shown | Which side PTT transmits on. |
| DW list | `dual_list` | dual | 0 to 255 | 0 | Number of a scan list. Dual watch also looks at its channels, 16 at most. The PTT never transmits on them. 0: no list. |
| DW look at | `dual_round` | dual | 0 = One<br>1 = All | 0 = One | With a list: one channel at each interval, in turn, or all of them at once. All misses less there, and more on the side shown. |

## Settings > GPS

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| GPS Enabled | `gps_enabled` | gps | 0 = Off<br>1 = On | 0 = Off | GPS receiver on. |
| GPS Set Time | `gps_set_time` | gps | 0 = Off<br>1 = On | 0 = Off | Set the clock from GPS. |
| UTC Timezone | `utc_offset_30min` | gps | -24 to 28 | 0 | Time zone, half hours from UTC (2 is UTC+1). |
| Format | `gps_format` | gps | 0 = DD<br>1 = DMS<br>2 = UTM<br>3 = MGRS | 0 = DD | How the GPS screen shows the position; Up and Down there change it too. |
| Trip bearing | `gps_trip_to` | gps | 0 = From start<br>1 = To start | 0 = From start | Trip line of the GPS screen: bearing from the start point (set with Enter) to here, or from here back to it. |
| Track log | `gpx_log` | radio | 0 = Off<br>1 = 10 s<br>2 = 30 s<br>3 = 60 s | 0 = Off | While the GPS has a fix, write the position every period to /gpx/YYYYMMDD.gpx (UTC day). |
| Signal log | `gps_survey` | gps | 0 = Off<br>1 = 2 s<br>2 = 5 s<br>3 = 15 s | 0 = Off | While the GPS has a fix, write the position and the signal level of the channel every period to /signal/YYYYMMDD.csv (UTC day). |

## Settings > RTTY

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| SMS Mode | `rtty_sms` | rtty | 0 = Off<br>1 = On | 0 = Off | Read the SMS envelopes of the RTTY received. Messages are always sent as SMS. |
| SMS Source ID | `rtty_sms_source` | rtty | 0 to 16777215 | 0 | 24-bit sender ID. |
| SMS Destination ID | `rtty_sms_destination` | rtty | 0 to 16777215 | 0 | 24-bit destination ID. |

## Settings > POCSAG

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Destination RIC | `pocsag_ric` | pocsag | 0 to 2097151 | 0 | Pager address sent to. |
| Baud Rate | `pocsag_baud` | pocsag | 512, 1200, 2400 | 1200 | 512, 1200 or 2400. |
| Own RIC | `pocsag_own_ric` | pocsag | 0 to 2097151 | 0 | Address received; 0 accepts all. |
| TX shift | `pocsag_tx_shift_100hz` | pocsag | -99 to 99 | 60 | Frequency correction of POCSAG TX, 100 Hz units. |
| RIC filter | `pocsag_ric_filter` | pocsag | 0 = All<br>1 = Listed | 0 = All | Pages kept: All takes the own RIC, or every RIC without one; Listed also the RICs of /pocsag/rics.csv. |
| Pagers | `pager_rx` | radio | 0 = Both<br>1 = POCSAG<br>2 = FLEX | 0 = Both | Pages received: POCSAG at the baud rate set, FLEX at any of its speeds. FLEX needs the modified radio. |
| Merge copies | `pocsag_copies` | pocsag | 0 = Off<br>1 = 30 s<br>2 = 2 min<br>3 = 5 min<br>4 = 15 min | 2 = 2 min | Networks send a page several times. For so long after the last copy the same text to the same RIC is one page, and the best copy is kept. |
| Save pages | `pocsag_save` | pocsag | 0 = Off<br>1 = On | 1 = On | Each page kept is also added to /pocsag/pages.csv (date, time UTC, RIC, name, function, text), so pages stay after the list's 10 and after power off. |

## Settings > CW

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Speed WPM | `cw_wpm` | cw | 5 to 60 | 20 | Words per minute. |
| Keying Mode | `cw_keying` | cw | 0 = Carrier<br>1 = Audio tone | 0 = Carrier | Key the carrier, or a tone on FM. |

## Games

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Radio games | `games_radio` | ui | 0 = Off<br>1 = On | 0 = Off | Games between two radios on this channel, in the APRS, M17 or DMR mode. Invitations, moves and answers transmit without PTT. |

## Messages

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| SSTV Speaker | `sstv_speaker` | sstv | 0 = Off<br>1 = On | 0 = Off | Received SSTV audio on the speaker. |
| SSTV Save | `sstv_save` | sstv | 0 = Off<br>1 = On (partial too)<br>2 = Full only | 0 = Off | Save received pictures to /sstv. |
| SSTV Keep | `sstv_keep` | sstv | 0 = 5<br>1 = 10<br>2 = 20<br>3 = 50<br>4 = 100 | 2 = 20 | Pictures kept; the oldest go. |
| Mesh relay | `mesh_relay` | radio | 0 = Off<br>1 = On | 0 = Off | Rebroadcast mesh messages of other stations after a random delay. This transmits. |
| Mesh ACK | `mesh_ack` | radio | 0 = Off<br>1 = On | 0 = Off | Answer mesh messages addressed to this radio that ask an acknowledgement. This transmits. |
| Mesh hops | `mesh_ttl` | radio | 1 to 7 | 3 | How many relays may forward the mesh messages this radio sends, 1 to 7. |
| Text PTT | `ptt_text` | radio | 0 = Compose<br>1 = Send last | 0 = Compose | PTT in RTTY, POCSAG and CW. Compose: opens a new message for the mode. Send last: sends again the last message sent in the mode, or opens a new one if there is none. |
| SSTV TX | `sstv_tx_mode` | sstv | 0 = Martin M1<br>1 = Robot 36<br>2 = Robot 72<br>3 = Scottie S1<br>4 = Scottie S2<br>5 = Martin M2<br>6 = PD50<br>7 = PD90<br>8 = PD120<br>9 = PD160<br>10 = PD180<br>11 = PD240<br>12 = PD290<br>13 = SC2-180 | 0 = Martin M1 | Mode SSTV pictures are sent in. Seconds a picture takes: Martin M1 114, M2 58, Robot 36 and 72 as named, Scottie S1 110, S2 71, SC2-180 182, PD about the number in the name. |
| Repeat | `msg_repeat` | radio | 0 = Off<br>1 = 2<br>2 = 3<br>3 = 5 | 0 = Off | How often a DMR or APRS message is sent again, each time after a longer time, until the other radio answers that it has it. For APRS the radio stays in that mode until then. |
| Notice | `msg_notice` | radio | 0 = Off<br>1 = 10 s<br>2 = Until a key | 2 = Until a key | A box on the screen with the sender and the start of each message received, call alerts too. The key that closes it does nothing else. |
| Sound | `msg_sound` | radio | 0 = Off<br>1 = On | 1 = On | A tone for each message received. |
| Mode list | `msg_modes` | radio | 0 = Short<br>1 = All | 0 = Short | New Message shows the usual modes and the others behind More modes, or all in one list. |
| Inbox rows | `msg_rows` | radio | 0 = 2 lines<br>1 = 1 line | 0 = 2 lines | Two lines: who and when, below it the text. One line: who and the start of the text, twice as many messages on the screen. |

## Settings > Scope & Fox

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Scope step | `scope_step` | scope | 0 = 5 kHz<br>1 = 6.25 kHz<br>2 = 10 kHz<br>3 = 12.5 kHz<br>4 = 25 kHz<br>5 = 50 kHz<br>6 = 100 kHz | 3 = 12.5 kHz | Band scope bin step. |
| Scope bins | `scope_bins` | scope | 0 = 32<br>1 = 64<br>2 = 128 | 1 = 64 | Bins in a sweep. |
| Waterfall | `scope_waterfall` | scope | 0 = Off<br>1 = On | 1 = On | Show waterfall rows. |
| Band edge | `scope_wrap` | scope | 0 = Stop<br>1 = Wrap | 0 = Stop | At a band edge, wrap to the other band. |
| Settle | `scope_settle` | scope | 0 = 500 us<br>1 = 250 us<br>2 = 1000 us<br>3 = 2000 us | 0 = 500 us | Wait after a retune before reading the RSSI. |
| 1st RSSI | `scope_keep_first` | scope | 0 = Drop<br>1 = Keep | 0 = Drop | Keep the first RSSI after a retune. |
| Peak fall | `scope_decay` | scope | 0 = 1 dB<br>1 = 2 dB<br>2 = 4 dB<br>3 = Hold | 0 = 1 dB | Peak marker fall per sweep. |
| Bar top | `scope_range` | scope | 0 = -47 dBm<br>1 = -37 dBm<br>2 = -57 dBm<br>3 = -67 dBm | 0 = -47 dBm | Level at the top of the bars. |
| Fox beep | `fox_beep` | fox | 0 = Off<br>1 = On | 1 = On | Beep that rises with the signal. |
| Fox pitch | `fox_pitch` | fox | 0 = 400-1600 Hz<br>1 = 600-2400 Hz<br>2 = 300-3000 Hz | 0 = 400-1600 Hz | Pitch range of the beep. |
| Fox volume | `fox_volume` | fox | 0 = Volume knob<br>1 = 25%<br>2 = 50%<br>3 = 75%<br>4 = 100% | 0 = Volume knob | Beep volume. |
| Fox top | `fox_top` | fox | 0 = -40 dBm<br>1 = -30 dBm<br>2 = -50 dBm<br>3 = -60 dBm | 0 = -40 dBm | Signal at the top pitch. |
| Fox period | `fox_period` | fox | 0 = 600 ms<br>1 = 300 ms<br>2 = 1000 ms<br>3 = 1500 ms | 0 = 600 ms | Time between beeps. |
| Peaks | `scope_peaks_off` | scope | 0 = Shown<br>1 = Off | 0 = Shown | Peak hold markers on the scope bars; Peak fall sets how they drop. |
| Auto listen | `scope_capture` | scope | 0 = Off<br>1 = 10 dB<br>2 = 15 dB<br>3 = 20 dB | 0 = Off | The scope stops and listens on a signal this far above the noise, and moves on after the scan hang time. |
| Fox direction | `fox_ear` | fox | 0 = Off<br>1 = On | 0 = Off | On: a tone without pauses in place of the beeps, for turning with an antenna. It uses the whole pitch range for the strongest and the weakest signal of the last seconds, so small changes are heard too. 2 on the fox hunt screen switches it. |
| Fox history | `fox_history` | fox | 0 = 1 min<br>1 = 5 min<br>2 = 15 min<br>3 = 60 min | 1 = 5 min | Time the history of the level shows; \* on the fox hunt screen opens it. A change starts it again. |
| Fox log | `fox_log` | fox | 0 = Off<br>1 = On | 0 = Off | During a fox hunt a line per second in /log/foxhunt.csv: time, frequency, level and, with a GPS fix, the position. |

## Settings > Radio > Logging

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Log During RX | `log_flush_rx` | log | 0 = Off<br>1 = On<br>2 = At 50%<br>3 = At 75%<br>4 = At 90% | 0 = Off | Write the log to flash while receiving (a write can stall audio). |
| Log Period | `log_period` | log | 0 = 1 s<br>1 = 5 s<br>2 = 15 s<br>3 = 60 s | 1 = 5 s | How often the log is written. |
| Log Level | `log_level` | log | 0 = Error<br>1 = Warning<br>2 = Info<br>3 = Debug | 3 = Debug | Least important line kept. |
| Log Buffer | `log_ring` | log | 0 = 1 KB<br>1 = 2 KB<br>2 = 4 KB<br>3 = 8 KB | 1 = 2 KB | RAM buffer of the log, used from the next start. Takes effect at the next start. |
| Event Log | `event_log` | log | 0 = Off<br>1 = On | 1 = On | Keep a log of calls and events in /log/events.bin. |

## Settings > Recorder

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Auto record | `rec_auto` | recorder | 0 = Off<br>1 = RX<br>2 = TX<br>3 = Both | 0 = Off | Records every over of the modes switched on below into its own file, in this direction. |
| Auto FM | `rec_fm` | recorder | 0 = Off<br>1 = On | 1 = On | Auto record takes FM overs. |
| Auto M17 | `rec_m17` | recorder | 0 = Off<br>1 = On | 1 = On | Auto record takes M17 overs. |
| Auto DMR | `rec_dmr` | recorder | 0 = Off<br>1 = On | 1 = On | Auto record takes DMR and DMR2 overs. |
| Auto YSF | `rec_ysf` | recorder | 0 = Off<br>1 = On | 1 = On | Auto record takes System Fusion overs. |
| Manual | `rec_manual_dir` | recorder | 1 = RX<br>2 = TX<br>3 = Both | 3 = Both | What a recording started on the Recorder screen takes from the radio. |
| FM format | `rec_fm_format` | recorder | 0 = Codec2<br>1 = AMBE+2<br>2 = WAV<br>3 = WAV ulaw | 0 = Codec2 | Format of FM recordings. M17 and DMR are always stored as received, never re-encoded. Codec2 can be sent in M17, AMBE+2 in DMR; WAV plays on a PC, in the WAV format setting. |
| Mic format | `rec_memo_format` | recorder | 0 = Codec2<br>1 = AMBE+2<br>2 = WAV<br>3 = WAV ulaw | 2 = WAV | Format of microphone memos. Codec2 can be sent in M17, AMBE+2 in DMR; WAV plays on a PC, in the WAV format setting. |
| FM TX rec | `rec_fm_tx` | recorder | 0 = Off<br>1 = On | 0 = Off | Sends FM transmit audio through the processor so own FM overs can be recorded, as WAV, also when FM format is a codec. FM mic gain still sets the level. |
| RX stops play | `rec_rx_stops_play` | recorder | 0 = Off<br>1 = On | 1 = On | A signal that starts during playback ends it; one already there when it began does not. |
| Commit | `rec_commit` | recorder | 0 = At end<br>1 = 10 s<br>2 = 30 s<br>3 = 60 s | 2 = 30 s | How often a recording is made safe on flash while it runs. |
| Hang | `rec_hang` | recorder | 0 = 1 s<br>1 = 2 s<br>2 = 5 s<br>3 = 10 s | 1 = 2 s | Silence that ends an auto recorded over. |
| Min free | `rec_min_free` | recorder | 0 = 64 KB<br>1 = 256 KB<br>2 = 1 MB<br>3 = 4 MB | 1 = 256 KB | Recording stops when less space than this is left. |
| Audio rate | `audio_rate` | recorder | 0 = 8 kHz<br>1 = 16 kHz | 0 = 8 kHz | Sample rate of WAV recordings and of the USB sound card's recording stream. Codec2 files and everything transmitted stay at 8 kHz. WAV files of 8 and 16 kHz play at their own rate; other rates are refused. 16 kHz doubles the size of WAV files. |
| WAV format | `rec_wav_format` | recorder | 0 = 16-bit<br>1 = ADPCM<br>2 = mu-law | 0 = 16-bit | How WAV recordings store the sound. 16-bit is full quality; ADPCM is a quarter of the size, mu-law half, both close to it for speech. Playback reads all three; the USB sound card stays 16-bit. |

## Settings > DMR Extras

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Alias TX | `dmr_alias_tx` | dmr | 0 = Off<br>1 = On | 0 = Off | Send the callsign as talker alias in the embedded signalling of the calls. Off by default. |
| Radio check reply | `dmr_radio_check_reply` | dmr | 0 = Off<br>1 = On | 0 = Off | Answer a radio check addressed to this radio, which transmits. Off by default. |
| Call alert ack | `dmr_call_alert_ack` | dmr | 0 = Off<br>1 = On | 0 = Off | Acknowledge a call alert addressed to this radio, which transmits. Off by default. |
| Data ack | `dmr_data_ack` | dmr | 0 = Off<br>1 = On | 0 = Off | Answer confirmed data packets addressed to this radio, which transmits: received, or which parts to send again. Without it the sender repeats them. Off by default. |
| Preamble | `dmr_preamble` | dmr | 0 = Off<br>1 = 2<br>2 = 4<br>3 = 8<br>4 = 12<br>5 = 16<br>6 = 24<br>7 = 32 | 0 = Off | Bursts of 60 ms sent before a data packet, for radios that save battery between calls: 16 are one second. Not sent before an answer, or within 3 s of other data. |
| Answer pings | `dmr_ping_reply` | dmr | 0 = Off<br>1 = On | 0 = Off | Answer the pings of other radios to this one, which transmits. With USB Network on the PC answers instead. Off by default. |
| Reply time | `dmr_reply` | dmr | 0 = Off<br>1 = 3 s<br>2 = 5 s<br>3 = 10 s<br>4 = 20 s | 0 = Off | For this long after a call PTT answers it: the caller of a private call, else the talkgroup. After that it calls the channel's contact. |
| When busy | `dmr_admit` | dmr | 0 = Always send<br>1 = Not in calls<br>2 = Not on signal | 0 = Always send | When PTT is refused: never, during a call on the timeslot, or while any DMR signal is received. An emergency is never refused. |
| Call tones | `dmr_tones` | dmr | 0 = Off<br>1 = End, refused<br>2 = All | 0 = Off | Tones at the end of a call and when PTT is refused; All adds one when the transmission starts. |
| USB net TX | `usb_net_tx` | storage | 0 = Off<br>1 = On<br>2 = Confirmed | 0 = Off | What USB Network sends from the PC to other radios, in a DMR or M17 channel: nothing, packets sent once, or confirmed ones, which are repeated until the other radio answers. Off by default. |
| UDP compress | `dmr_udp_compress` | dmr | 0 = Off<br>1 = Auto<br>2 = All | 0 = Off | Shorter headers for the UDP packets a PC sends to other radios, one or two bursts less each. Auto leaves the ports of text and location services alone. In M17 the contents get shorter too. The other radio has to know them. Off by default. |
| Emergency | `dmr_emergency` | dmr | 0 = Off<br>1 = Alarm<br>2 = Alarm+calls | 0 = Off | What the Emergency key action (Settings > Accessibility > F1) sends: the alarm, or also the emergency bit in the calls until it is pressed again. Off by default. |
| CC finder | `dmr_cc_finder` | dmr | 0 = Off<br>1 = On | 0 = Off | Receive any colour code and show the colour code of the signal heard. |
| Search repeater | `dmr_roam` | dmr | 0 = Off<br>1 = 10 s<br>2 = 30 s<br>3 = 1 min<br>4 = 2 min<br>5 = 5 min<br>6 = 10 min | 0 = Off | When the DMR repeater of the channel is not heard for this long, listen for the other repeaters of the zone with its contact, and stay on the strongest one. |
| Open repeater | `dmr_roam_wake` | dmr | 0 = Off<br>1 = On | 0 = Off | With Search repeater, transmit a short burst to each repeater before the radio listens, so that it answers. It is sent once a minute or less often, never on a busy channel. Off by default. |
| Send position | `dmr_position_tx` | dmr | 0 = Off<br>1 = On | 0 = Off | Send the own GPS position within DMR voice calls: radios that know it show where this radio is. Everyone on the channel receives it. Off by default. |
| Voice level | `dmr_voice_level` | dmr | 0 = As sent<br>1 = Auto<br>2 = -6 dB<br>3 = +6 dB<br>4 = +12 dB | 0 = As sent | Volume of the DMR calls received: as sent, set by the radio so that every caller is as loud as the others, or always lower or stronger by some dB. |

## Settings > Radio > File transfer

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| File receive | `file_rx` | radio | 0 = Off<br>1 = On | 0 = Off | On: files sent to this radio's DMR ID are saved in /inbox, and the radio answers each chunk, which transmits. Files sent to a talkgroup are saved too, without an answer. Off: it never answers. |
| Group spare | `share_spare` | radio | 0 = 25 %<br>1 = 50 %<br>2 = 100 % | 1 = 50 % | How much more is sent with a file for a talkgroup, for the radios to replace what they miss, as none can ask for it again. More takes longer. |
| After a break | `file_retry` | radio | 0 = Stop<br>1 = 5 min<br>2 = 15 min<br>3 = 60 min | 0 = Stop | When the other radio is no longer heard while a file is sent, ask it again every 40 s for this long, and go on where it stopped. TRANSMITS by itself meanwhile. |

## Tools > Scripts > Settings

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| May transmit | `script_tx` | radio | 0 = Off<br>1 = On | 0 = Off | Let the scripts on the radio transmit, within the limits below. Receive only channels stay so. |
| At power-on | `script_boot` | radio | 0 = Off<br>1 = On | 0 = Off | Start the scripts of /scripts/autostart.txt. A key held at power-on skips them. |
| Longest TX | `script_tx_time` | radio | 0 = 5 s<br>1 = 10 s<br>2 = 30 s<br>3 = 1 min<br>4 = 2 min<br>5 = 3 min | 1 = 10 s | When a transmission of a script is ended. |
| Share | `script_tx_share` | radio | 0 = 1 %<br>1 = 5 %<br>2 = 10 %<br>3 = 25 %<br>4 = 50 % | 1 = 5 % | How much of the time scripts may be on the air. It is counted over five minutes. |
| From MHz | `script_tx_low_hz` | radio | 0 to 4294967295 | 433050000 | Lowest frequency scripts may transmit on, Hz. |
| To MHz | `script_tx_high_hz` | radio | 0 to 4294967295 | 434790000 | Highest frequency scripts may transmit on, Hz. |

## Tools > More tools > Settings

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Track shift | `sat_doppler` | gps | 0 = Off<br>1 = RX<br>2 = RX+TX | 0 = Off | Frequency correction for the speed of a station in space, while the radio keeps track of it: when it receives, or also when it transmits. |
| Track pictures | `sat_picture` | gps | 0 = 500 Hz<br>1 = 1000 Hz<br>2 = 2000 Hz<br>3 = Never | 2 = 2000 Hz | Each change of the frequency leaves a gap in an SSTV picture being received. While there is one the frequency is changed only when it is off by this much. |
| Lowest track | `sat_min_elevation` | gps | 0 = 0<br>1 = 5<br>2 = 10<br>3 = 15<br>4 = 20<br>5 = 25<br>6 = 30<br>7 = 35<br>8 = 40<br>9 = 45 | 2 = 10 | A station in space that rises less high than this is not listed. |
| Top of map | `radar_course_up` | gps | 0 = N<br>1 = Direction | 0 = N | What is at the top of the map of APRS stations: N, or the direction the radio goes in. |
| Own position | `gps_fixed` | gps | 0 = Off<br>1 = On | 0 = Off | Without GPS, use the position stored in the radio, for what the screen shows. Send own position decides if it is sent. |
| Send own position | `gps_fixed_send` | gps | 0 = Off<br>1 = On | 0 = Off | Without GPS, APRS beacons and DMR send the position stored in the radio too, for a radio that stays in one place. Everybody can read it. |
| Display offset | `converter_on` | radio | 0 = Off<br>1 = On | 0 = Off | The radio shows and speaks every frequency with an offset, for a device before the radio that moves the band. The offset is set in More tools. |
| TX with offset | `converter_tx` | radio | 0 = Off<br>1 = On | 0 = Off | Transmit also while the display offset is on. Off protects the device before the radio from its power. |
| Audio low | `rx_bass` | radio | -4 to 4 | 0 | Low tones of received voice, in steps of 3 dB. FM voice then goes through the radio's filter, but not while the audio is recorded. |
| Audio 1 kHz | `rx_mid` | radio | -4 to 4 | 0 | Tones about 1000 Hz of received voice, in steps of 3 dB. |
| Audio high | `rx_treble` | radio | -4 to 4 | 0 | High tones of received voice, in steps of 3 dB. |
| Tone filter | `rx_notch` | radio | 0 = Off<br>1 = Manual<br>2 = Auto | 0 = Off | Takes a tone that does not stop out of received voice: the one at the set frequency, or the strongest found. |
| Tone filter Hz | `rx_notch_hz` | radio | 300 to 3000, in steps of 10 | 1000 | Frequency of the manual tone filter. |
| Alarm | `schedule_alert` | radio | 0 = Off<br>1 = Screen<br>2 = Beep | 2 = Beep | What the radio does at each time set in a file on the radio: show its text, and with Beep also a tone. |
| Tune on alarm | `schedule_tune` | radio | 0 = Off<br>1 = On | 0 = Off | At each time set in the file, go to the channel given there, and back after it. Nothing is transmitted while there. Enter stays there, Esc goes back. |
| No answer | `rec_missed` | recorder | 0 = Off<br>1 = List<br>2 = Record | 1 = List | Calls to the own ID or callsign that get no answer: a list of them, and their number on the screen. With Record each call to this radio is also recorded. It needs the event log. |
| CW speed | `cw_train_speed` | cw | 0 = 8<br>1 = 12<br>2 = 16<br>3 = 24 | 1 = 12 | Speed of the CW letters of More tools, in words per minute (WPM). |
| CW letters | `cw_train_lesson` | cw | 1 to 35 | 1 | How many letters the CW of More tools has: 1 is the first two, each step adds one. |
| Over report | `over_report` | radio | 0 = Off<br>1 = 5 s<br>2 = 10 s<br>3 = Next over | 1 = 5 s | After each reception show on the main screen how long it was, and its average and strongest level: for this time, or until the next one ends. It needs the event log. |
| Quiet stations | `roll_quiet` | radio | 0 = Off<br>1 = 5 min<br>2 = 10 min<br>3 = 15 min<br>4 = 30 min<br>5 = 60 min | 4 = 30 min | Net control marks a station that was not heard for this long. Heard are callsigns and DMR IDs of the event log, and what you mark by hand. |
| Shortcuts | `shortcuts` | radio | 0 = Off<br>1 = Menu<br>2 = Menu and held | 2 = Menu and held | Where a digit runs what Tools > More tools > Shortcuts gave it: in the main menu, and also held on the main screens. A digit without a shortcut does what it always did. |
| Zone by place | `zone_auto` | radio | 0 = Off<br>1 = Ask<br>2 = Switch | 0 = Off | When the radio comes into the area of a zone, given in Tools > More tools > Zone places: ask to use the zone, or switch to it by itself from the memory screen. It needs the GPS or an own position. |
| Battery log | `battery_log` | ui | 0 = Off<br>1 = On | 0 = Off | Writes the time, the voltage and the charge to /log/battery.csv each minute. The page Battery shows the last day without it. |
| QR code | `qr_content` | ui | 0 = Position<br>1 = Map link<br>2 = Callsign<br>3 = DMR ID<br>4 = Channel | 0 = Position | What the page QR code shows for the camera of a phone. Map link opens openstreetmap.org at the position. Nothing is transmitted. |
| Audio peaks | `spectrum_peaks` | ui | 0 = Off<br>1 = On | 1 = On | The page Audio spectrum also shows the highest level of the last moments of each frequency. |

## Settings > System Fusion

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| TX group | `ysf_dgid_tx` | ysf | 0 to 99 | 0 | Group number of the System Fusion calls sent, 0 to 99. Some repeaters select what they connect to by it; 0 is the default. |
| RX group | `ysf_dgid_rx` | ysf | 0 to 99 | 0 | Receive only the System Fusion calls with this group number. With 0 all of them are heard. |

## Settings > OOK Remotes

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Receive | `ook_rx` | ook | 0 = Off<br>1 = On | 1 = On | The mode OOK also receives remotes and lists them. |
| RX level | `ook_rx_level` | ook | 0 to 9 | 4 | How much noise the OOK receiver takes with a signal: 0 is the least, 9 the longest reach. |

## Tools > More tools > Relay

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Repeat voice | `parrot` | radio | 0 = Off<br>1 = Until off<br>2 = Always | 0 = Off | Each over received is recorded and sent again when the channel is quiet. With Until off this ends with the power. It transmits by itself. |
| Wait | `parrot_pause` | radio | 0 = 0.5 s<br>1 = 1 s<br>2 = 2 s<br>3 = 5 s | 1 = 1 s | Time from the end of an over until it is sent again. |
| CW ID | `parrot_id` | radio | 0 = Off<br>1 = On | 1 = On | In FM, send the callsign in CW after the first over sent again, then every 10 minutes. |
| Longest TX | `relay_time` | radio | 0 = 5 s<br>1 = 10 s<br>2 = 30 s<br>3 = 1 min<br>4 = 2 min<br>5 = 3 min | 2 = 30 s | When a transmission is ended that sends again what was received. |
| Share of time | `relay_share` | radio | 0 = 1 %<br>1 = 5 %<br>2 = 10 %<br>3 = 25 %<br>4 = 50 % | 2 = 10 % | How much of the time the radio may send again what it received. It is counted over five minutes. |
| Hotspot TX | `hotspot_tx` | radio | 0 = Off<br>1 = On | 0 = Off | Transmit what a hotspot program on the PC sends with rtxctl mmdvm. It transmits by itself, within Longest TX and Share of time. |
| Repeat text | `gateway` | radio | 0 = Off<br>1 = Until off<br>2 = Always | 0 = Off | Each message received is sent again in another mode, to the contact with the name Relay. The radio changes the mode for it. It transmits by itself. |
| Text channel | `gateway_channel` | radio | 0 to 9999 | 0 | Number of the memory channel the messages are sent again on. 0 is the frequency in use. DMR needs a channel. |

## Tools > Status by radio

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Answer | `remote_status` | radio | 0 = Off<br>1 = Status<br>2 = All | 0 = Off | The answer to another radio that asks over DMR or M17 data. Status: the mode and the time. All: also battery and position, to who knows the network password. The radio then transmits by itself, and everyone hears the position. |

## Messages > Settings

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Private text | `msg_encrypt` | radio | 0 = Off<br>1 = On | 0 = Off | Text over M17 and DMR to a contact with a key is sent so that only who has the key can read it, or not at all. Off: all in clear. Warning: by law amateurs may almost never do this. |

## Tools > Web pages

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Network | `net_way` | storage | 0 = Radio<br>1 = PC | 0 = Radio | How the network tools of the radio reach others. Radio: other stations over DMR and M17 data, which TRANSMITS. PC: through the USB port, if the PC lets the radio use its network. |

## Tools > More tools > Lone worker

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Ask after | `lone_time` | radio | 0 = Off<br>1 = 5 min<br>2 = 10 min<br>3 = 15 min<br>4 = 30 min<br>5 = 45 min<br>6 = 1 hour<br>7 = 2 hours | 0 = Off | Timer for somebody alone: after this time without a key or the PTT the radio asks for one, then counts down, then sounds the alarm. Not with the knob off. |
| Answer in | `lone_answer` | radio | 0 = 30 s<br>1 = 1 min<br>2 = 2 min<br>3 = 5 min | 1 = 1 min | Time for the answer, with a beep every 5 s. After it 30 s are counted down on the whole screen, with a beep each second. |
| Alarm (TX) | `lone_alarm` | radio | 0 = Siren only<br>1 = DMR emergency<br>2 = APRS emergency | 0 = Siren only | What the alarm does besides the siren. DMR: TRANSMITS the emergency, which has to be on in DMR Extras. APRS: TRANSMITS an SOS beacon each minute. Only while the radio is in that mode, on the channel in use, and where it may transmit. |

## Settings > All modes

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Receive all | `rx_all` | radio | 0 = Off<br>1 = On | 0 = Off | On an FM or digital voice channel, find out which mode is received and play it: FM, DMR, M17, System Fusion, NXDN, D-STAR, P25. The PTT always sends in the mode of the channel. The first half second of an over is lost. Not with VOX, Dual watch or the parrot. |
| Keep mode | `rx_all_hold` | radio | 0 = 1 s<br>1 = 3 s<br>2 = 5 s<br>3 = 10 s | 1 = 3 s | After an over, wait this long for another one in the same mode. Then it is not cut off at the start. |
| FM after | `rx_all_fm` | radio | 0 = Off<br>1 = 0.5 s<br>2 = 1 s<br>3 = 2 s | 2 = 1 s | A signal in which no digital mode is found after this time is played as FM. Off: only digital modes are received. |

## Settings > NXDN

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Rate | `nxdn_rate` | nxdn | 0 = 4800<br>1 = 9600 | 0 = 4800 | Bits per second of NXDN: 4800 in 6.25 kHz or 9600 in 12.5 kHz. Both stations need the same. |
| RX RAN | `nxdn_rx_ran` | nxdn | 0 to 63 | 0 | Receive only the NXDN calls with this access number. With 0 all of them are heard. The number of a channel comes first. |
| TX RAN | `nxdn_tx_ran` | nxdn | 0 to 63 | 0 | Access number of the NXDN calls sent, 0 to 63. A repeater needs its own. The number of a channel comes first. |
| Own ID | `nxdn_id` | nxdn | 0 to 65519 | 0 | Your NXDN unit ID, 1 to 65519. With 0 the radio does not transmit in NXDN. |
| Call to | `nxdn_dest` | nxdn | 1 to 65535 | 65535 | Whom the PTT calls in NXDN on a channel without a contact: a group or a unit, 65535 for everyone. |
| Call type | `nxdn_private` | nxdn | 0 = Group<br>1 = Private | 0 = Group | Whether the ID to call is a group or one unit. |

## Settings > D-STAR

| Entry | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| Transmit | `dstar_tx` | dstar | 0 = Off<br>1 = On | 0 = Off | Whether the PTT sends voice in D-STAR. It needs your callsign, Settings > M17 > Callsign. |
| Suffix | `dstar_suffix` | dstar | text, up to 4 characters | empty | Up to four letters sent after your callsign in D-STAR, such as the name of the radio. |
| Call to | `dstar_ur` | dstar | text, up to 8 characters | `CQCQCQ` | The station called in D-STAR, CQCQCQ for everyone. Repeaters take commands here as well. |
| RPT1 | `dstar_rpt1` | dstar | text, up to 8 characters | empty | Callsign of the D-STAR repeater you use, its letter in the eighth place. Empty: direct, without a repeater. |
| RPT2 | `dstar_rpt2` | dstar | text, up to 8 characters | empty | Where the D-STAR repeater sends the call: another one, or the gateway with G in the eighth place. Empty: the same repeater. |
| Message | `dstar_text` | dstar | text, up to 20 characters | empty | A text of up to 20 letters sent along with the voice in D-STAR. |

## Set elsewhere

These have no entry in a settings menu. Change them where the first column
says, in the file, or with `rtxctl.py config set`.

| Where | Key | Section | Values | Default | Meaning |
|---|---|---|---|---|---|
| - | `brightness` | ui | 5 to 100 | 100 | Backlight level, percent. No menu on these radios. |
| - | `contrast` | ui | 0 to 255 | 255 | LCD contrast, on displays that have one. Not used: these displays have no contrast setting. |
| Main screen > Moni > Squelch | `sql_dbm` | radio | -127 to -61 | -110 | Squelch opens above this signal, dBm. |
| rtxctl.py rssi-cal | `rssi_offset_vhf` | radio | -50 to 50 | 0 | Correction added to the RSSI below 300 MHz, dB. |
| rtxctl.py rssi-cal | `rssi_offset_uhf` | radio | -50 to 50 | 0 | Correction added to the RSSI from 300 MHz, dB. |
| Main screen > M17 destination | `m17_dest` | m17 | text, up to 9 characters | empty | Destination callsign, empty for broadcast. |
| Scan screen > skip key | `scan_skip` | scan | raw data | - | Skipped channels: 32 numbers + 1, 2 bytes each, little endian; 0 is a free slot. |
| - | `dual_vfo_b` | dual | raw data | - | VFO of side B, in [vfo_b]. |
| - | `rtty_sms_sequence` | rtty | 0 to 255 | 0 | Sequence number of the next SMS packet; counts up by itself. |
| - | `aprs_to` | aprs | text, up to 9 characters | empty | Addressee a new APRS message starts with, until one was sent. |
| OOK screen | `ook_profile` | ook | 0 to 63 | 0 | Preset PTT sends: line of /ook/presets.csv, 0 is the first. |
| - | `csv_merge` | storage | 0 = Mirror (it is deleted)<br>1 = Merge (it stays) | 0 = Mirror (it is deleted) | What an import of channels.csv and contacts.csv does with a record the file leaves out (USB Files, rtxctl.py config import). |
| USB Network > Services | `net_services` | storage | 0 = Off<br>1 = Page<br>2 = Page, test | 0 = Off | What the radio itself answers on USB Network: nothing, the page of the radio, or also the test services. By radio: see Answer by radio. |
| USB Network > Page may change | `net_change` | storage | 0 = Off<br>1 = On | 0 = Off | Let the page of the radio change the frequency, the mode and some settings, and keep messages. It needs the password and never transmits. |
| USB Network > Password | `net_password` | storage | text, up to 20 characters | empty | Password for the radio on USB Network, 6 to 20 characters. Without one the network only reads the status. Kept here as text, like the PIN: do not use one that is used elsewhere. |
| USB Network > By radio > Answer | `net_air` | storage | 0 = Off<br>1 = On | 0 = Off | The services also answer other stations over DMR and M17 data. The radio then TRANSMITS BY ITSELF, also with nobody near it, whenever a station asks its DMR ID. USB Network need not be open; while it is, see While PC is on. |
| USB Network > By radio > Changes | `net_air_change` | storage | 0 = Off<br>1 = On | 0 = Off | Take forms of the web page by radio too. Page may change has to be on as well. Everyone hears what is sent. |
| USB Network > By radio > Host link | `net_air_hostlink` | storage | 0 = Off<br>1 = On | 0 = Off | Let who knows the password read the radio with rtxctl by radio, and change its channel. It never transmits, starts the bootloader or writes the flash. |
| USB Network > By radio > Refusals | `net_air_errors` | storage | 0 = Off<br>1 = On | 0 = Off | Also answer by radio that a port is closed. Off: silence. |
| USB Network > By radio > Contacts only | `net_air_contacts` | storage | 0 = Off<br>1 = On | 0 = Off | By radio answer only DMR IDs that are in the contacts. An ID is easily forged: this saves time on the air, it protects nothing. |
| USB Network > By radio > Longest answer | `net_air_time` | storage | 0 = 5 s<br>1 = 10 s<br>2 = 30 s<br>3 = 1 min<br>4 = 2 min<br>5 = 3 min | 1 = 10 s | When a transmission of the services is ended. |
| USB Network > By radio > Share of time | `net_air_share` | storage | 0 = 1 %<br>1 = 5 %<br>2 = 10 %<br>3 = 25 %<br>4 = 50 % | 2 = 10 % | How much of the time the services and the answers to pings may be on the air, counted over five minutes. After that: silence. |
| USB Network > Addresses | `net_address` | storage | 0 = 10.184<br>1 = 12.ID<br>2 = Own | 0 = 10.184 | IP addresses on USB Network. 10.184: private, 10.184 and the end of the ID. 12.ID: radio N is 12.N, as DMR radios do, not for a PC that needs 12.x. Own: the own address, others from the file /config/hosts.txt. On the air it is 12.ID always. From the next start of USB Network. |
| USB Network > Own IP | `net_ip` | storage | text, up to 18 characters | empty | Address of the PC with Addresses on Own, like 44.1.2.3/24. Any is taken; 44.x is for licensed amateurs who were given it. The radio itself is the last one of that network. \* is the dot, # the slash. |
| USB Network > Web pages > Position | `net_page_position` | storage | 0 = Off<br>1 = On | 0 = Off | Show the GPS position on the web page. Needs the password. |
| USB Network > Web pages > Messages | `net_page_messages` | storage | 0 = Off<br>1 = On | 0 = Off | Show the messages received and sent on the web page. Needs the password. |
| USB Network > Web pages > Calls | `net_page_calls` | storage | 0 = Off<br>1 = On | 0 = Off | Show the stations heard and the calls on the web page. Needs the password. |
| USB Network > Web pages > Event log | `net_page_log` | storage | 0 = Off<br>1 = On | 0 = Off | Show the event log on the web page. Needs the password. |
| USB Network > Web pages > Contacts | `net_page_contacts` | storage | 0 = Off<br>1 = On | 0 = Off | Show the contacts on the web page. Needs the password. |
| USB Network > Web pages > Channels | `net_page_channels` | storage | 0 = Off<br>1 = On | 0 = Off | Show the channels on the web page. |
| USB Network > Web pages > Recordings | `net_page_recordings` | storage | 0 = Off<br>1 = On | 0 = Off | Show the recordings on the web page. Needs the password. |
| USB Network > Web pages > Pictures | `net_page_pictures` | storage | 0 = Off<br>1 = On | 0 = Off | Show the SSTV pictures on the web page. Needs the password. |
| USB Network > Web pages > Battery, memory | `net_page_details` | storage | 0 = Off<br>1 = On | 0 = Off | Show the battery and the memory in use on the web page. |
| USB Network > Web pages > Scripts | `net_page_scripts` | storage | 0 = Off<br>1 = On | 0 = Off | Show the scripts and their log on the web page. Needs the password. |
| USB Network > Web pages > Folder www | `net_page_www` | storage | 0 = Off<br>1 = On | 0 = Off | Show the pages in the folder www on the web page. |
| USB Network > Web pages > Board | `net_page_board` | storage | 0 = Off<br>1 = On | 0 = Off | Show the message board on the web page. |
| USB Network > Web pages > Radio settings | `net_page_config` | storage | 0 = Off<br>1 = On | 0 = Off | Show the frequency, the mode and the settings on the web page. Needs the password. |
| USB Network > Web pages > Page scripts | `net_page_run` | storage | 0 = Off<br>1 = On | 0 = Off | Show what a script in the folder www writes on the web page. Needs the password. |
| USB Network > Web pages > All files | `net_page_files` | storage | 0 = Off<br>1 = On | 0 = Off | Show all files but the settings and keys on the web page. Needs the password. |
| - | `gps_fixed_lat` | gps | -90000000 to 90000000 | 0 | The stored position, N. Set it in More tools. |
| - | `gps_fixed_lon` | gps | -180000000 to 180000000 | 0 | The stored position. Set it in More tools. |
| - | `converter_offset` | radio | -1000000000 to 1000000000 | 0 | Added to the frequency of the radio when it is shown, in steps of 100 Hz. Set it in More tools. |
| USB Network > Name search | `net_dns` | storage | text, up to 15 characters | empty | IP address of who finds the address of a name for the radio, like 9.9.9.9. Empty: the PC is asked. By radio it is a station, as a DMR ID or an address; without one only addresses are used by radio. |
| USB Network > Web pages > APRS stations | `net_page_aprs` | storage | 0 = Off<br>1 = On | 0 = Off | Show the APRS stations heard on the web page, and with Position on how far they are. Needs the password. |
| USB Network > Web pages > Pager messages | `net_page_pocsag` | storage | 0 = Off<br>1 = On | 0 = Off | Show the last pager messages received on the web page. Needs the password. |
| USB Network > Web pages > Sensors, remotes | `net_page_sensors` | storage | 0 = Off<br>1 = On | 0 = Off | Show the sensors and remotes heard in the mode OOK on the web page. Needs the password. |
| USB Network > Web pages > Weather balloons | `net_page_sonde` | storage | 0 = Off<br>1 = On | 0 = Off | Show the weather balloons heard in the mode SONDE on the web page. |
| USB Network > Web pages > Weather warnings | `net_page_warnings` | storage | 0 = Off<br>1 = On | 0 = Off | Show the weather warnings received on the web page. |
| USB Network > Web pages > Signal | `net_page_signal` | storage | 0 = Off<br>1 = On | 0 = Off | Show the signal of the last minutes on the web page as a line, and the band scope while it is open. |
| USB Network > Web pages > Satellites | `net_page_satellites` | storage | 0 = Off<br>1 = On | 0 = Off | Show when the satellites of the folder sat are up next on the web page. Needs the password: the times say where the radio is. |
| USB Network > Web pages > Chat | `net_page_chat` | storage | 0 = Off<br>1 = On | 0 = Off | A chat room on the web page, for any number of people. Who may write there: see Writing. |
| USB Network > Web pages > Games | `net_page_games` | storage | 0 = Off<br>1 = On | 0 = Off | Two little games on the web page. |
| USB Network > Web pages > About | `net_page_about` | storage | 0 = Off<br>1 = On | 0 = Off | Show the model, the firmware, the callsign and the number of guests on the web page. |
| USB Network > Writing | `net_write` | storage | 0 = Nobody<br>1 = Password<br>2 = Everyone | 1 = Password | In the chat room and on the board of the web page. Password: who knows it. Everyone: EVERYONE ON THE NETWORK reads and writes there without the password. Nobody can transmit or change the radio with it. |
| USB Network > Edit files | `net_edit` | storage | 0 = Off<br>1 = On | 0 = Off | Edit text files up to 8000 bytes on the web page, at the cable only. It needs the password, Page may change, and All files in Web pages. |
| USB Network > By radio > Writing | `net_air_write` | storage | 0 = Nobody<br>1 = Password<br>2 = Everyone | 0 = Nobody | As Writing of USB Network, for stations that open the web page by radio. Each page they open is transmitted. |
| USB Network > Read password | `net_read_password` | storage | text, up to 20 characters | empty | A second password for others, 6 to 20 characters: who logs in with it sees what the password shows, and changes nothing. It counts only while Password is set. Empty: there is none. |
| USB Network > Command line | `net_shell` | storage | 0 = Off<br>1 = Safe<br>2 = Password | 0 = Off | Take commands as text from the network, on port 23. It needs the password. Safe: the password itself is never sent. Password: it may also be sent as text, and EVERYONE WHO LISTENS CAN READ IT. By radio it only reads, and only with Answer on. |
| USB Network > Group messages | `net_chat` | storage | 0 = Off<br>1 = On | 0 = Off | Port 87 takes lines of text from everyone on the network and sends each to all the others, also to the chat of the web page. By radio only with Answer on: then the radio TRANSMITS BY ITSELF what others write. |
| USB Network > By radio > While PC is on | `net_air_usb` | storage | 0 = PC<br>1 = Services<br>2 = Second ID | 0 = PC | Who answers other stations while USB Network is open. PC: the PC alone. Services: the radio on the ports of its services, the PC on all others. Second ID: the radio has a DMR ID of its own for this, also without the PC. Only with Answer on. |
| USB Network > By radio > Second ID | `net_air_id` | storage | 0 to 16777215 | 0 | Another DMR ID, which only the network services of the radio use. Never use the ID of another station. 0: none. |

## Unused

Kept only so that old settings files still load: `sql_level`, `rtty_text`, `pocsag_text`, `cw_text`, `aprs_text`, `ook1_name`, `ook1_code`, `ook1_pulse_us`, `ook1_repeats`, `ook1_protocol`, `ook1_argument`, `ook1_extra`, `ook1_configured`, `ook2_name`, `ook2_code`, `ook2_pulse_us`, `ook2_repeats`, `ook2_protocol`, `ook2_argument`, `ook2_extra`, `ook2_configured`, `ook3_name`, `ook3_code`, `ook3_pulse_us`, `ook3_repeats`, `ook3_protocol`, `ook3_argument`, `ook3_extra`, `ook3_configured`, `ook4_name`, `ook4_code`, `ook4_pulse_us`, `ook4_repeats`, `ook4_protocol`, `ook4_argument`, `ook4_extra`, `ook4_configured`.
