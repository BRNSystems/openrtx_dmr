/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "core/ook_presets.h"
#include "core/pocsag_rx.h"
#include "core/settings_help.h"
#include "core/settings_table.h"
#include "settings_help_packed.h"

/*
 * The comments of the settings file (core/config_file.h). Labels and value
 * names are those of the menus; a setting with no menu says how else it
 * is set.
 */

#define H(w, t, c) { .where = (w), .text = (t), .choices = (c) }

#define OFF_ON "Off|On"
// The message texts the text modes had before the messenger sent them
#define UNUSED_TEXT                                                    \
    "Unused: messages are written in the messenger. A text left here " \
    "is added to its quick texts at boot."
#define PALETTE_NAMES                                               \
    "Black|White|Grey|Charcoal|Light grey|Red|Dark red|Green|Lime|" \
    "Dark green|Blue|Navy|Yellow|Amber|Orange|Cyan|Magenta|Pink"
#define RL "Tools > More tools > Relay > "
#define MT "Tools > More tools > Settings > "
#define LW "Tools > More tools > Lone worker > "
#define D "Settings > Display > "
#define G "Settings > GPS > "
#define T "Settings > Radio > TX & shift > "

// Names of the enum tx_power_level values, in their order
#ifdef PLATFORM_MDUV3x0P
#define POWER_HIGH "5W|10W"
#else
#define POWER_HIGH "4W|5W"
#endif
#define POWER_CHOICES                                     \
    "50mW|250mW|500mW|750mW|1W|2W|3W|" POWER_HIGH "|+W-|" \
    "25mW|10mW|5mW|1mW|Min"
#define SC "Settings > Radio > Scan > "
#define DW "Settings > Radio > Dual watch > "
#define LG "Settings > Radio > Logging > "
#define ST "Settings > Radio > USB & screen > "
#define MD "Settings > Radio > Modem & debug > "
#define FM "Settings > FM > "
#define DMR "Settings > DMR > "
#define M17 "Settings > M17 > "
#define DX "Settings > DMR Extras > "
#define YS "Settings > System Fusion > "
#define NX "Settings > NXDN > "
#define DS "Settings > D-STAR > "
#define RT "Settings > RTTY > "
#define PG "Settings > POCSAG > "
#define XF "Settings > Radio > File transfer > "
#define CW "Settings > CW > "
#define AB "Settings > APRS > Beacons > "
#define SS "Messages > "
#define SF "Settings > Scope & Fox > "
#define AC "Settings > Accessibility > "
#define SE "Settings > Selcall > "
#define AM "Settings > All modes > "
#define NW "USB Network > "
#define NWP NW "Web pages > "
#define NWA NW "By radio > "
#define SR "Tools > Scripts > Settings > "
#define KEY_ACTION_NAMES                                             \
    "Default|None|Scan|A/B|Dual watch|Scope|Recorder|TX power|Mode|" \
    "Bandwidth|Key lock|Macro menu|Voice|Call alert|Radio check|Emergency|" \
    "Summary|Sql up|Sql down|Next step|APRS emergency|DMR listen all"
#define RC "Settings > Recorder > "

/*
 * The OOK profiles of settings_t, unused since 2026-12-25: the presets are
 * in /ook/presets.csv, which is made from these once.
 */
#define OOK_OLD \
    "Unused: OOK presets are in " OOK_PRESETS_FILE ", made from this once."
#define OOK_HELP(p)                                       \
    [SETTING_OOK##p##_NAME] = H(NULL, OOK_OLD, NULL),     \
    [SETTING_OOK##p##_CODE] = H(NULL, OOK_OLD, NULL),     \
    [SETTING_OOK##p##_PULSE_US] = H(NULL, OOK_OLD, NULL), \
    [SETTING_OOK##p##_REPEATS] = H(NULL, OOK_OLD, NULL),  \
    [SETTING_OOK##p##_PROTOCOL] = H(NULL, OOK_OLD, NULL), \
    [SETTING_OOK##p##_ARGUMENT] = H(NULL, OOK_OLD, NULL), \
    [SETTING_OOK##p##_EXTRA] = H(NULL, OOK_OLD, NULL),    \
    [SETTING_OOK##p##_CONFIGURED] = H(NULL, OOK_OLD, NULL)

/*
 * The texts, for scripts/help_pack.py: the build packs them into
 * settings_help_packed.h, which the code below reads. Not used otherwise, so
 * that the compiler leaves them out. scripts/settings_doc.py reads them too.
 */
struct settingHelp {
    const char *where;   ///< HELP_WHERE; NULL: none.
    const char *text;    ///< HELP_TEXT
    const char *choices; ///< HELP_CHOICES
};

static const struct settingHelp __attribute__((unused)) help[SETTING_COUNT] = {
    // Display and keys
    [SETTING_BRIGHTNESS] = H(D "Brightness", "Backlight level, percent.", NULL),
    [SETTING_CONTRAST] = H(D "Contrast",
                           "LCD contrast, on displays that "
                           "have one.",
                           NULL),
    [SETTING_DISPLAY_TIMER] = H(D "Timer",
                                "Backlight off after this long "
                                "without a key.",
                                "Off|5 s|10 s|15 s|20 s|25 s|30 s|1 min|"
                                "2 min|3 min|4 min|5 min|15 min|30 min|"
                                "45 min|1 hour"),
    [SETTING_BATTERY_ICON] = H(D "Battery Icon",
                               "Battery as an icon "
                               "instead of a percentage.",
                               OFF_ON),
    [SETTING_SMETER_SCALE] = H(D "S-meter S9", "Level the S-meter calls S9.",
                               "-73 dBm (HF)|-93 dBm (VHF/UHF)"),
    [SETTING_LONG_PRESS] = H(AC "Long press",
                             "How long a key is held for "
                             "a long press.",
                             "500 ms|700 ms|1000 ms|1500 ms"),
    [SETTING_MACRO_LATCH] = H(AC "Macro Latch",
                              "The macro menu (Moni) "
                              "stays open after Moni is released.",
                              OFF_ON),
    [SETTING_VP_LEVEL] = H(AC "Voice", "Voice prompts.",
                           "None|Beep|Low|Medium|High"),
    [SETTING_VP_PHONETIC] = H(AC "Phonetic",
                              "Spell letters phonetically "
                              "(Alfa, Bravo).",
                              OFF_ON),
    [SETTING_SCREENSHOT_KEY] = H(ST "Screenshot",
                                 "Keys that save the "
                                 "screen as a BMP in /screens.",
                                 "Off|Moni+F1"),

    // Radio
    [SETTING_CALLSIGN] = H(M17 "Callsign",
                           "Your callsign, for M17, APRS, "
                           "RTTY and CW.",
                           NULL),
    [SETTING_SQL_LEVEL] = H(NULL,
                            "Unused where there is sql_dbm: the old squelch "
                            "level, kept for older files.",
                            NULL),
    [SETTING_SQL_DBM] = H("Main screen > Moni > Squelch",
                          "Squelch opens "
                          "above this signal, dBm.",
                          NULL),
    [SETTING_SQL_HYSTERESIS] = H(FM "Sql hyst.",
                                 "The squelch opens this much above its "
                                 "level and closes this much below it.",
                                 "1 dB|2 dB|3 dB|4 dB"),
    [SETTING_VOX_LEVEL] = H(FM "VOX (TX)",
                            "In FM, speech transmits without the PTT: 0 off, "
                            "1 loud speech only, 9 the quietest. The radio "
                            "listens only while nothing is received and its "
                            "speaker is silent. The start of the first word is "
                            "not sent. An over ends at the TX timer, or after 3 "
                            "minutes when the timer is off.",
                            NULL),
    [SETTING_VOX_HANG] = H(FM "VOX hang",
                           "How long it is quiet before an over started by "
                           "VOX ends.",
                           "0.5 s|1 s|2 s|3 s"),
    [SETTING_DTMF_KEYS] = H(FM "DTMF keys",
                            "In FM, the keys pressed on the main screens "
                            "while transmitting are sent as DTMF tones "
                            "instead of the microphone. The # key sends the "
                            "tone burst, or DTMF too.",
                            "0-9 and *|0-9, * and #|Off"),
    [SETTING_FM_ADMIT] = H(FM "When busy",
                           "When PTT is refused in FM: never, while the "
                           "squelch is open, or then only if the signal does "
                           "not have the RX tone. Press PTT again once the "
                           "channel is free.",
                           "Always send|Not on signal|Only on RX tone"),
    [SETTING_BATTERY_WARN] = H(AC "Battery beep",
                               "Two low beeps when the battery reaches 20, 10 "
                               "and 5 %.",
                               OFF_ON),
    [SETTING_RSSI_OFFSET_VHF] = H("rtxctl.py rssi-cal",
                                  "Correction added "
                                  "to the RSSI below 300 MHz, dB.",
                                  NULL),
    [SETTING_RSSI_OFFSET_UHF] = H("rtxctl.py rssi-cal",
                                  "Correction added "
                                  "to the RSSI from 300 MHz, dB.",
                                  NULL),
    [SETTING_TX_POWER_LEVEL] = H(T "TX Power Level",
                                 "Power of every transmission. The radio "
                                 "lists them from Min up, Custom APC last; "
                                 "the levels below 50 mW are estimates "
                                 "(see tx_low_trim).",
                                 POWER_CHOICES),
    [SETTING_TX_POWER_CUSTOM] = H(T "Custom APC",
                                  "Power-control DAC value "
                                  "used by the last power level (+W-).",
                                  NULL),
    [SETTING_PULSE_PA_HOLD] = H(T "Pulse PA Hold",
                                "OOK and CW: the PA "
                                "stays on and only the power control is "
                                "keyed.",
                                OFF_ON),
    [SETTING_PULSE_PA_LEAD_MS] = H(T "Pulse PA Lead",
                                   "OOK and CW: time "
                                   "from TX start to the first pulse, ms.",
                                   NULL),
    [SETTING_BANDPLAN_REGION] = H(T "Shift Region",
                                  "IARU region of the "
                                  "band plan used by Auto Shift.",
                                  "Region 1 (Europe, Africa)|"
                                  "Region 2 (Americas)|Region 3 (Asia)"),
    [SETTING_SHIFT_AUTO] = H(T "Auto Shift",
                             "In VFO mode, set the "
                             "repeater shift from the band plan.",
                             OFF_ON),
    [SETTING_TX_STATUS] = H(T "TX Status",
                            "Status line with power and "
                            "battery while transmitting.",
                            OFF_ON),
    [SETTING_TX_TIMER] = H(T "TX Timer",
                           "Transmit time limit, shown as a "
                           "bar.",
                           "Off|0:30|1:00|2:00|3:00|5:00"),
    [SETTING_TX_TIMER_END] = H(T "Timer ends TX",
                               "The TX timer ends an FM transmission "
                               "when it runs out, or is only shown. A TX "
                               "latched by PTT toggle always ends, at "
                               "3:00 with the timer Off.",
                               "Shown only|Ends TX"),
    [SETTING_TOT_ALERT] = H(T "Timer alert",
                            "Beep before the TX timer runs out.",
                            "Off|10 s before|30 s before"),
    [SETTING_PTT_TOGGLE] = H(T "PTT toggle",
                             "FM: a short PTT press keeps transmitting "
                             "and the next press ends it; a long press "
                             "transmits while held.",
                             OFF_ON),
    [SETTING_TX_IN_MENUS] =
        H(T "PTT in menus",
          "On: the PTT, also that of the PC and VOX, transmits from every "
          "screen, on the channel of the main screen. Not with the PIN or "
          "Lock PTT on. Off: only from the main screens.",
          OFF_ON),
    [SETTING_TX_OWN] =
        H(T "TX without PTT",
          "Where the radio may send what no PTT started: messages, answers, "
          "beacons, files, scripts. Any screen: also in menus and with locked "
          "keys. Also when dark: it then TRANSMITS IN THE DARK too, whatever "
          "Stay on, TX is set to. Each of them still has to be on.",
          "Main screen|Any screen|Also when dark"),

    // FM
    [SETTING_FM_MIC_GAIN] = H(FM "Mic gain", "FM microphone gain, dB.", NULL),
    [SETTING_TONE_SEARCH_TX] = H(FM "Search sets",
                                 "Tone search: the tone found becomes the "
                                 "RX tone, or the RX and TX tones.",
                                 "RX tone|RX and TX"),
    [SETTING_SQL_MODE] = H(FM "Sql type",
                           "What opens the squelch: the signal strength, "
                           "how quiet the received audio is, or both.",
                           "RSSI|Noise|Both"),
    [SETTING_NOISE_SQL] = H(FM "Noise sql",
                            "Noise squelch level: 1 opens on almost "
                            "anything, 21 only on a clean signal.",
                            NULL),
    [SETTING_TONE_TAIL] = H(FM "Tone tail",
                            "At PTT release, keep the "
                            "carrier without CTCSS (or with the DCS "
                            "turn-off code) so the receiver squelch closes "
                            "without a noise burst. 120 or 180 degrees: the "
                            "CTCSS tone stays, turned by that much, which "
                            "many radios close on faster.",
                            "Off|On|120 degrees|180 degrees"),
    [SETTING_TONE_TAIL_MS] = H(FM "Tail time",
                               "Length of the tone tail, "
                               "ms.",
                               NULL),
    [SETTING_TONE_TAIL_DCS] = H(FM "DCS tail",
                                "What the tail sends on a "
                                "DCS channel.",
                                "Turn-off (134.4 Hz)|No code"),
    [SETTING_ROGER_BEEP] = H(FM "Roger beep",
                             "Tone pattern sent at PTT release, "
                             "before the tone tail; PTT again cuts "
                             "it.",
                             "Off|Beep|High-low|Rising|K|Chirp"),
    [SETTING_TONE_SEARCH_KIND] = H(FM "Search for",
                                   "What Tone search looks for. A DCS "
                                   "sweep is slow, about 1.5 minutes.",
                                   "All|CTCSS|DCS"),
    [SETTING_SELCALL_STD] = H(SE "Standard",
                              "5-tone standard of the IDs sent and shown "
                              "in FM.",
                              "Off|ZVEI1|CCIR|EEA"),
    [SETTING_SELCALL_WHEN] = H(SE "Send at",
                               "When the ID goes out: before the "
                               "microphone at PTT press, or at release "
                               "before the roger beep.",
                               "PTT press|PTT release|Both|Never"),
    [SETTING_FM_DATA_ID] = H(SE "Data IDs",
                             "Show the ID a station sends in FM as a short "
                             "burst of data, on the main screen and in the "
                             "log: MDC1200 of Motorola, FleetSync of "
                             "Kenwood. Takes memory while in FM.",
                             "Off|MDC1200|FleetSync|Both"),
    [SETTING_MDC_TX] = H(SE "Send MDC1200",
                         "Send the own MDC1200 ID in FM, a short burst of "
                         "data at PTT press, at release, or both. The "
                         "microphone then goes through the processor, as "
                         "with FM TX audio of the recorder.",
                         "Off|PTT press|PTT release|Both"),
    [SETTING_MDC_ID] = H(SE "MDC1200 ID",
                         "Own MDC1200 unit ID, four digits; nothing is "
                         "sent without one or with 0000.",
                         NULL),
    [SETTING_MDC_DELAY] = H(SE "MDC1200 delay",
                            "Silence before the ID at PTT press, for the "
                            "receivers and repeaters to open.",
                            "100 ms|200 ms|400 ms|800 ms"),
    [SETTING_SAME_RX] = H(SE "Warnings",
                          "FM: show the warnings that a station sends as "
                          "data before it reads them (US), as a message. "
                          "All: with the ones that are only a test. Takes "
                          "memory while in FM.",
                          "Off|Warnings|All"),
    [SETTING_DTMF_RX] = H(SE "Show DTMF",
                          "FM: show the DTMF digits received on the main "
                          "screen and in the log. Takes about 8 KB of memory "
                          "while in FM.",
                          OFF_ON),
    [SETTING_CODE_SQL] = H(SE "Code squelch",
                           "FM: the speaker stays silent until a station "
                           "sends this: the own 5-tone ID (Standard has to "
                           "be set), or the DTMF code. Your own PTT opens it "
                           "too.",
                           "Off|5-tone ID|DTMF code"),
    [SETTING_CODE_SQL_HOLD] = H(SE "Stays open",
                                "Code squelch: silent again after this time "
                                "without a signal.",
                                "10 s|30 s|1 min|5 min"),
    [SETTING_CODE_SQL_BEEP] = H(SE "Beep when called",
                                "Code squelch: beeps when the code opens it.",
                                OFF_ON),
    [SETTING_DTMF_CODE] = H(SE "DTMF code",
                            "Code squelch: up to 8 of 0-9, A-D, * and #. It "
                            "may come after other digits. Without one, or with "
                            "other characters, nothing opens the squelch.",
                            NULL),
    [SETTING_MARINE_RX] = H(SE "Ships",
                            "FM: show the data that ships send. DSC: calls "
                            "and distress alerts of channel 70, 156.525 MHz, "
                            "as messages. ATIS: the number of a ship on "
                            "inland waters after it spoke. Takes memory while "
                            "in FM.",
                            "Off|DSC|ATIS|Both"),
    [SETTING_SELCALL_RX] = H(SE "Show callers",
                             "Show the 5-tone ID a station sends in FM on "
                             "the main screen and in the log. Takes about "
                             "8 KB of memory while in FM.",
                             OFF_ON),
    [SETTING_SELCALL_ID] = H(SE "ID",
                             "Own 5-tone ID, five digits; a digit "
                             "equal to the one before is sent as the "
                             "repeat tone.",
                             NULL),
    [SETTING_PIN] = H("Settings > Security > PIN",
                      "Asked at power-on, 4 to 8 digits; empty for "
                      "none. Not security: settings.ini holds it, and "
                      "the host link clears it.",
                      NULL),
    [SETTING_BLACKOUT] = H("Settings > Security > Blackout",
                           "Keeps the TX and RX LEDs dark; with Screen, "
                           "receiving and transmitting no longer light "
                           "the backlight either. Keys still do. "
                           "Everything: 30 s after the last key the radio "
                           "is dark, silent and without keys, but on. Hold "
                           "the menu key 2 s to use it again.",
                           "Off|LEDs|LEDs and screen|Everything"),
    [SETTING_AUTO_LOCK] = H("Settings > Security > Auto key lock",
                            "Locks the keys on the main screens this long "
                            "after the last key or PTT. The side key and 9 "
                            "unlock them.",
                            "Off|10 s|30 s|1 min|5 min"),
    [SETTING_TX_LOCK] =
        H("Settings > Security > Receive only",
          "On: the radio transmits nothing, whatever asks for it: PTT, "
          "answers, beacons, PC, scripts, network. Only the keys of the radio "
          "switch it off again.",
          OFF_ON),
    [SETTING_AUTO_TX_MINUTE] =
        H("Settings > Security > Auto TX, minute",
          "How often in a minute the radio transmits by itself at most, all "
          "functions together: beacons, acknowledgements, answers to a ping, "
          "digipeater, mesh, parrot, gateway. More is not sent.",
          "No limit|2|5|10|20|30"),
    [SETTING_AUTO_TX_HOUR] =
        H("Settings > Security > Auto TX, hour",
          "The same for an hour. Not counted: what you, the PC or a script "
          "send, the SOS beacon, and file transfers and network services, "
          "which have limits of their own.",
          "No limit|10|30|60|120|300"),
    [SETTING_LOCK_PTT] = H("Settings > Security > Lock PTT",
                           "On: while the keys are locked the radio does not "
                           "transmit, beacons and answers included, if "
                           "TX without PTT is Main screen. Off: the "
                           "PTT works with locked keys.",
                           "Off|On"),

    [SETTING_STANDBY] = H("Settings > Security > Knob off",
                          "With the volume knob off the radio is off, or "
                          "stays on: dark, silent and without keys, "
                          "while receive, scan and recording go on. The "
                          "battery level is not shown then.",
                          "Power off|Stay on"),
    [SETTING_STANDBY_TIME] = H("Settings > Security > Stay on for",
                               "The radio goes off after this long with "
                               "the knob off.",
                               "1 h|4 h|12 h|24 h"),
    [SETTING_STANDBY_TX] = H("Settings > Security > Stay on, TX",
                             "What the radio may transmit with the knob off "
                             "or dark. Answers: only answers to what it "
                             "receives, no beacons and no PTT. See also "
                             "TX without PTT.",
                             "Off|On|Answers"),
    [SETTING_STANDBY_START] =
        H("Settings > Security > When dark, do",
          "What the radio starts as it goes dark or the knob is off, and ends "
          "after. Scan and dual watch only from the main screen. Script: "
          "the one with the name dark.",
          "Nothing|Scan|Dual watch|Script"),
    [SETTING_STANDBY_PIN] = H("Settings > Security > PIN after dark",
                              "The radio asks for the PIN after it was dark "
                              "or the knob off, not only at power on.",
                              "Off|On"),
    [SETTING_APRS_BEACON] =
        H(AB "Beacon",
          "Send the position by itself after this time, in the APRS mode or "
          "on the frequency for other modes. Needs a GPS fix. Transmits "
          "without PTT, on a quiet channel.",
          "Off|1 min|2 min|5 min|10 min|15 min|30 min|60 min"),
    [SETTING_APRS_MOVE] =
        H(AB "After move",
          "Send the position by itself when this far from the last one, in "
          "meter, not more than every 30 s. Transmits without PTT.",
          "Off|100|200|300|500|1000|2000|3000"),
    [SETTING_APRS_ACK] =
        H("Settings > APRS > Acknowledge",
          "APRS mode: answer a message to your callsign that asks for it. "
          "Transmits without PTT.",
          "Off|On"),
    [SETTING_APRS_PATH] =
        H("Settings > APRS > Path",
          "Which digipeater relays the beacons and answers.",
          "Direct|WIDE1-1|WIDE1-1, WIDE2-1"),
    [SETTING_APRS_SMART] =
        H(AB "By speed",
          "The faster you move, the more often the position is sent, and at "
          "a turn too. It replaces Beacon. Transmits without PTT.",
          "Off|On foot|Bicycle|Car"),
    [SETTING_APRS_SLOW] =
        H(AB "When slow",
          "By speed: time between two beacons at a low speed or standing.",
          "5 min|10 min|15 min|20 min|30 min|60 min"),
    [SETTING_APRS_FAST] =
        H(AB "When fast",
          "By speed: time between two beacons at a high speed.",
          "30 s|1 min|2 min|3 min|5 min"),
    [SETTING_APRS_DECAY] =
        H(AB "Rarer standing",
          "Where you stay within 100 m, the time to the next beacon doubles "
          "each time, up to an hour.",
          OFF_ON),
    [SETTING_APRS_SYMBOL] =
        H(AB "Symbol",
          "How maps show you: the table, / or a backslash or an overlay 0-9 "
          "A-Z, and the code. /> is a car, /[ a person, /b a bicycle.",
          NULL),
    [SETTING_APRS_COMMENT] =
        H(AB "Comment", "Text sent with your position, 27 characters.", NULL),
    [SETTING_APRS_DATA] =
        H(AB "Send also",
          "What the GPS gives and goes with the position: course and speed "
          "while moving, the altitude.",
          "Nothing|Course|Altitude|Both"),
    [SETTING_APRS_SSID] =
        H("Settings > APRS > SSID",
          "Number after your callsign in APRS. In callsign: as you wrote it "
          "there, none if you did not.",
          "In callsign|0|1|2|3|4|5|6|7|8|9|10|11|12|13|14|15"),
    [SETTING_APRS_FREQUENCY] =
        H(AB "Frequency",
          "Beacons from other modes than APRS go out here, in Hz: the radio "
          "changes there for a moment and comes back. 0: beacons in the "
          "APRS mode only, on its channel.",
          NULL),
    [SETTING_APRS_POWER] =
        H(AB "TX power",
          "Power of the beacons from other modes. As set: the power of the "
          "channel in use.",
          "As set|" POWER_CHOICES),
    [SETTING_APRS_WIDE] =
        H(AB "Width",
          "Bandwidth of the beacons from other modes.",
          "12.5 kHz|25 kHz"),
    [SETTING_RX_SAVE] = H("Settings > Security > Battery save",
                          "On a channel quiet for 5 s the receiver is off, "
                          "and on for a moment every off time to look for "
                          "a signal above the squelch. The start of a call "
                          "or a short message may be lost.",
                          "Off|When dark|Always"),
    [SETTING_RX_SAVE_SLEEP] = H("Settings > Security > Off time",
                                "How long the receiver is off each time. "
                                "More time saves more battery, but more of a "
                                "call may be lost.",
                                "0.2 s|0.5 s|1 s|2 s"),

    // DMR
    [SETTING_DMR_ID] = H(DMR "DMR ID", "Your DMR ID, 0 when not set.", NULL),
    [SETTING_DMR_TG_FILTER] = H(DMR "TG filter", "Which calls are heard.",
                                "None (all)|TG+RXG (talkgroup and RX group)|"
                                "TG only"),
    [SETTING_DMR_CC_ANY] = H(DMR "Any CC", "Receive any colour code.", OFF_ON),
    [SETTING_DMR_MIC_GAIN] = H(DMR "Mic gain",
                               "DMR microphone gain step, "
                               "3 dB each.",
                               NULL),
    [SETTING_DMR_TX_SHIFT] = H(DMR "TX shift",
                               "Frequency correction of "
                               "DMR TX, 100 Hz units.",
                               NULL),
    [SETTING_DMR_DEVIATION_HZ] = H(MD "DMR Deviation",
                                   "Deviation of the "
                                   "outer DMR symbols, Hz.",
                                   NULL),

    // M17
    [SETTING_M17_CAN] = H(M17 "CAN", "Channel access number sent.", NULL),
    [SETTING_M17_CAN_RX] = H(M17 "CAN RX Check",
                             "Only play calls with "
                             "your CAN.",
                             OFF_ON),
    [SETTING_M17_DEST] = H("Main screen > M17 destination",
                           "Destination "
                           "callsign, empty for broadcast.",
                           NULL),
    [SETTING_M17_META_TEXT] = H(M17 "Meta Txt",
                                "Text sent along with M17 "
                                "voice.",
                                NULL),
    [SETTING_M17_DEVIATION_HZ] = H(MD "M17 Deviation",
                                   "Deviation of the "
                                   "outer M17 symbols, Hz.",
                                   NULL),
    [SETTING_M17_CMD_SEND] = H(M17 "Cmd Send",
                               "Reflector commands (from "
                               "Destinations) are sent at the next PTT or "
                               "at once.",
                               "PTT|Now"),
    [SETTING_M17_CMD_LENGTH] = H(M17 "Cmd Length",
                                 "Length of a command "
                                 "sent at once.",
                                 "6 frames (240 ms)|"
                                 "12 frames (480 ms)|25 frames (1 s)"),
    [SETTING_M17_BUSY_WAIT] = H(M17 "Busy Wait",
                                "Messages wait this long "
                                "for a free channel.",
                                "Off|2 s|5 s|10 s"),
    [SETTING_M17_SPEED] = H(M17 "IP Speed",
                            "How fast IP packets are sent. All but M17 are of "
                            "this firmware only: other radios do not read "
                            "them. Faster ones need a stronger signal. "
                            "Received at any speed. Auto finds the best "
                            "one from the answers to confirmed packets.",
                            "M17|1.3x|2x|2.6x|3.3x|4x|5x|Auto"),
    [SETTING_M17_PREAMBLE] = H(M17 "Preamble",
                               "Sent before a packet. A shorter one saves "
                               "time, but the other radio may miss it.",
                               "160 ms|80 ms|40 ms"),

    // System Fusion
    [SETTING_YSF_DEVIATION_HZ] = H(MD "YSF Deviation",
                                   "Deviation of the "
                                   "outer YSF symbols, Hz.",
                                   NULL),
    [SETTING_YSF_PREAMBLE] = H(MD "YSF Preamble",
                               "Frames sent before the "
                               "header.",
                               NULL),

    // Modem
    [SETTING_CHIP_PATH] = H(MD "Dbg Modem Path",
                            "M17 and YSF through the "
                            "MCU or the radio's own modem chip.",
                            "MCU|Chip"),
    [SETTING_CHIP_RX_INV_VHF] = H(MD "Dbg RX Inv VHF",
                                  "Invert the modem "
                                  "chip's received symbols on VHF.",
                                  OFF_ON),
    [SETTING_CHIP_RX_INV_UHF] = H(MD "Dbg RX Inv UHF",
                                  "Invert the modem "
                                  "chip's received symbols on UHF.",
                                  OFF_ON),
    [SETTING_CHIP_TX_INVERT] = H(MD "Dbg TX Invert",
                                 "Invert the symbols "
                                 "sent to the modem chip.",
                                 OFF_ON),
    [SETTING_CHIP_RX_GAIN] = H(MD "Dbg RX Gain",
                               "Modem chip RX gain, x1 "
                               "to x7.",
                               NULL),
    [SETTING_CHIP_IDLE] = H(MD "Dbg Idle Syms",
                            "Symbols the modem chip "
                            "sends while idle.",
                            "+1 -1|+1|-1|+3 -3"),
    [SETTING_CHIP_DIBITS] = H(MD "Dbg Dibits",
                              "Bit order of the modem "
                              "chip's symbols.",
                              "ETSI|Binary|Gray|Swapped"),
    [SETTING_CHIP_TIMEOUT] = H(MD "Dbg IRQ Timeout",
                               "Modem chip stall "
                               "time.",
                               "200 ms|100 ms|400 ms|800 ms"),

    // Scan
    [SETTING_SCAN_RESUME] = H(SC "Scan resume",
                              "When the scan moves on "
                              "from a busy channel.",
                              "Carrier (when it drops)|Time (after dwell)|"
                              "Never"),
    [SETTING_SCAN_PTT] = H(SC "Scan PTT",
                           "PTT during a scan transmits "
                           "on the start channel or stays where it "
                           "stopped.",
                           "Start|Stay"),
    [SETTING_SCAN_LIST_OFF] = H(SC "Scan list",
                                "A channel scan goes through the scan list "
                                "of the channel, if it has one with "
                                "channels, or always through the zone.",
                                "Use|Off"),
    [SETTING_SCAN_DELETE] = H(SC "Scan delete",
                              "How long a channel deleted during a scan is "
                              "left out.",
                              "This scan|Power off"),
    [SETTING_SCAN_PRIORITY_ON_STOP] = H(SC "Prio. on stop",
                                        "Also look at "
                                        "the priority channel while "
                                        "stopped.",
                                        "No|Yes"),
    [SETTING_SCAN_HANG] = H(SC "Scan hang",
                            "Wait after the carrier drops, "
                            "100 ms units.",
                            NULL),
    [SETTING_SCAN_DWELL] = H(SC "Scan dwell",
                             "Time on a busy channel with "
                             "Resume = Time, 100 ms units.",
                             NULL),
    [SETTING_SCAN_LOWER] = H(SC "Scan low",
                             "VFO scan lower edge, Hz; 0: "
                             "the band edge.",
                             NULL),
    [SETTING_SCAN_UPPER] = H(SC "Scan high",
                             "VFO scan upper edge, Hz; 0: "
                             "the band edge.",
                             NULL),
    [SETTING_SCAN_PRIORITY] = H(SC "Scan prio.",
                                "Priority channel number, "
                                "0 for none.",
                                NULL),
    [SETTING_SCAN_PRIORITY_TIME] = H(SC "Prio. time",
                                     "Seconds between "
                                     "looks at the priority channel.",
                                     NULL),
    [SETTING_SCAN_SKIP] = H("Scan screen > skip key",
                            "Skipped channels: "
                            "32 numbers + 1, 2 bytes each, little endian; "
                            "0 is a free slot.",
                            NULL),
    [SETTING_SCAN_GUARD] = H(SC "Scan guard",
                             "Activity ignored after a "
                             "retune, 10 ms units.",
                             NULL),
    [SETTING_SCAN_LISTEN_FM] = H(SC "Listen FM",
                                 "Time to detect an FM "
                                 "carrier, 10 ms units.",
                                 NULL),
    [SETTING_SCAN_LISTEN_TONE] = H(SC "Listen tone",
                                   "Time to detect a "
                                   "CTCSS/DCS tone, 10 ms units.",
                                   NULL),
    [SETTING_SCAN_LISTEN_DMR] = H(SC "Listen DMR",
                                  "Time to detect DMR, "
                                  "10 ms units.",
                                  NULL),
    [SETTING_SCAN_LISTEN_M17] = H(SC "Listen M17",
                                  "Time to detect M17, "
                                  "10 ms units.",
                                  NULL),
    [SETTING_SCAN_LISTEN_YSF] = H(SC "Listen YSF",
                                  "Time to detect YSF, "
                                  "10 ms units.",
                                  NULL),

    // Dual watch
    [SETTING_DUAL_WATCH] = H(DW "Dual watch",
                             "Watch side B while on side "
                             "A.",
                             OFF_ON),
    [SETTING_DUAL_MODE] = H(DW "DW mode", "On a signal on the other side.",
                            "Switch (listen there)|Stay (alert only)"),
    [SETTING_DUAL_QUIET] = H(DW "DW quiet",
                             "Home must be quiet this long "
                             "before a peek, 100 ms units.",
                             NULL),
    [SETTING_DUAL_INTERVAL] = H(DW "DW interval",
                                "Time between peeks, "
                                "100 ms units.",
                                NULL),
    [SETTING_DUAL_VFO_B] = H(NULL, "VFO of side B, in [vfo_b].", NULL),
    [SETTING_DUAL_HANG] = H(DW "DW hold",
                            "Stay after the signal ends, "
                            "100 ms units.",
                            NULL),
    [SETTING_DUAL_GUARD] = H(DW "DW settle",
                             "Settling after a retune, "
                             "10 ms units.",
                             NULL),
    [SETTING_DUAL_ALERT] = H(DW "DW alert", "Beep on activity.",
                             "Once|Every|Never"),
    [SETTING_DUAL_PTT] = H(DW "DW PTT", "Which side PTT transmits on.",
                           "Shown|Heard"),

    // GPS
    [SETTING_GPS_ENABLED] = H(G "GPS Enabled", "GPS receiver on.", OFF_ON),
    [SETTING_GPS_SET_TIME] = H(G "GPS Set Time", "Set the clock from GPS.",
                               OFF_ON),
    [SETTING_UTC_TIMEZONE] = H(G "UTC Timezone",
                               "Time zone, half hours "
                               "from UTC (2 is UTC+1).",
                               NULL),

    // RTTY
    [SETTING_RTTY_TEXT] = H(NULL, UNUSED_TEXT, NULL),
    [SETTING_RTTY_SMS] = H(RT "SMS Mode",
                           "Read the SMS envelopes of the RTTY received. "
                           "Messages are always sent as SMS.",
                           OFF_ON),
    [SETTING_RTTY_SMS_SOURCE] = H(RT "SMS Source ID", "24-bit sender ID.",
                                  NULL),
    [SETTING_RTTY_SMS_DESTINATION] = H(RT "SMS Destination ID",
                                       "24-bit "
                                       "destination ID.",
                                       NULL),
    [SETTING_RTTY_SMS_SEQUENCE] = H(NULL,
                                    "Sequence number of the next SMS "
                                    "packet; counts up by itself.",
                                    NULL),

    // POCSAG
    [SETTING_POCSAG_RIC] = H(PG "Destination RIC",
                             "Pager address sent "
                             "to.",
                             NULL),
    [SETTING_POCSAG_BAUD] = H(PG "Baud Rate", "512, 1200 or 2400.", NULL),
    [SETTING_POCSAG_TEXT] = H(NULL, UNUSED_TEXT, NULL),
    [SETTING_POCSAG_OWN_RIC] = H(PG "Own RIC",
                                 "Address received; 0 "
                                 "accepts all.",
                                 NULL),
    [SETTING_POCSAG_TX_SHIFT] = H(PG "TX shift",
                                  "Frequency correction of "
                                  "POCSAG TX, 100 Hz units.",
                                  NULL),

    // CW
    [SETTING_CW_TEXT] = H(NULL, UNUSED_TEXT, NULL),
    [SETTING_CW_WPM] = H(CW "Speed WPM", "Words per minute.", NULL),
    [SETTING_CW_KEYING] = H(CW "Keying Mode",
                            "Key the carrier, or a tone "
                            "on FM.",
                            "Carrier|Audio tone"),

    // APRS
    [SETTING_APRS_TO] = H(NULL,
                          "Addressee a new APRS message starts with, until "
                          "one was sent.",
                          NULL),
    [SETTING_APRS_TEXT] = H(NULL,
                            "Unused: APRS messages are written in the "
                            "messenger.",
                            NULL),
    [SETTING_APRS_DIGI] = H("Settings > APRS > Digipeater",
                            "APRS mode: repeat received frames whose path "
                            "asks for it. Fill-in repeats WIDE1-1, WIDE "
                            "also WIDE2-N. Transmits without PTT.",
                            "Off|Fill-in|WIDE"),
    [SETTING_APRS_FEC] = H("Settings > APRS > Error correction",
                           "Send APRS with error correction. For all: "
                           "every receiver can read it. Short: only "
                           "receivers that know this correction can. Both "
                           "are always received.",
                           "Off|For all|Short"),

    [SETTING_APRS_4800] =
        H("Settings > APRS > Speed",
          "Fast is 4800 baud FSK with error correction (IL2P), for links "
          "between stations set to it. Nothing else is then heard or sent "
          "in the APRS mode. Needs the audio modification.",
          "1200 baud|4800 baud"),
    [SETTING_KISS_TX] = H("Settings > APRS > KISS TX",
                          "Transmit the AX.25 frames a PC program (Direwolf, "
                          "Xastir, APRSdroid) sends through "
                          "rtxctl.py kiss, or straight with KISS serial. "
                          "Received frames reach the PC "
                          "whatever this says. Needs the APRS mode.",
                          "Off|On"),

    [SETTING_KISS_SERIAL] = H("Settings > APRS > KISS serial",
                              "A KISS program (Direwolf, Xastir) may open the "
                              "USB serial port of the radio itself. "
                              "rtxctl.py works as before.",
                              "Off|On"),

    [SETTING_GAMES_RADIO] = H("Games > Radio games",
                              "Games between two radios on this channel, in "
                              "the APRS, M17 or DMR mode. Invitations, moves "
                              "and answers transmit without PTT.",
                              "Off|On"),

    // OOK
    OOK_HELP(1),
    OOK_HELP(2),
    OOK_HELP(3),
    OOK_HELP(4),
    [SETTING_OOK_PROFILE] = H("OOK screen",
                              "Preset PTT sends: line of " OOK_PRESETS_FILE
                              ", 0 is the first.",
                              NULL),

    // SSTV
    [SETTING_SSTV_SPEAKER] = H(SS "SSTV Speaker",
                               "Received SSTV audio on the "
                               "speaker.",
                               OFF_ON),
    [SETTING_SSTV_SAVE] = H(SS "SSTV Save",
                            "Save received pictures to "
                            "/sstv.",
                            "Off|On (partial too)|Full only"),
    [SETTING_SSTV_KEEP] = H(SS "SSTV Keep", "Pictures kept; the oldest go.",
                            "5|10|20|50|100"),

    // Scope and fox hunt
    [SETTING_SCOPE_STEP] = H(SF "Scope step", "Band scope bin step.",
                             "5 kHz|6.25 kHz|10 kHz|12.5 kHz|25 kHz|50 kHz|"
                             "100 kHz"),
    [SETTING_SCOPE_BINS] = H(SF "Scope bins", "Bins in a sweep.", "32|64|128"),
    [SETTING_SCOPE_WATERFALL] = H(SF "Waterfall", "Show waterfall rows.",
                                  OFF_ON),
    [SETTING_SCOPE_WRAP] = H(SF "Band edge",
                             "At a band edge, wrap to the "
                             "other band.",
                             "Stop|Wrap"),
    [SETTING_SCOPE_SETTLE] = H(SF "Settle",
                               "Wait after a retune before "
                               "reading the RSSI.",
                               "500 us|250 us|1000 us|2000 us"),
    [SETTING_SCOPE_KEEP_FIRST] = H(SF "1st RSSI",
                                   "Keep the first RSSI "
                                   "after a retune.",
                                   "Drop|Keep"),
    [SETTING_SCOPE_DECAY] = H(SF "Peak fall", "Peak marker fall per sweep.",
                              "1 dB|2 dB|4 dB|Hold"),
    [SETTING_SCOPE_RANGE] = H(SF "Bar top", "Level at the top of the bars.",
                              "-47 dBm|-37 dBm|-57 dBm|-67 dBm"),
    [SETTING_FOX_BEEP] = H(SF "Fox beep", "Beep that rises with the signal.",
                           OFF_ON),
    [SETTING_FOX_PITCH] = H(SF "Fox pitch", "Pitch range of the beep.",
                            "400-1600 Hz|600-2400 Hz|300-3000 Hz"),
    [SETTING_FOX_VOLUME] = H(SF "Fox volume", "Beep volume.",
                             "Volume knob|25%|50%|75%|100%"),
    [SETTING_FOX_TOP] = H(SF "Fox top", "Signal at the top pitch.",
                          "-40 dBm|-30 dBm|-50 dBm|-60 dBm"),
    [SETTING_FOX_PERIOD] = H(SF "Fox period", "Time between beeps.",
                             "600 ms|300 ms|1000 ms|1500 ms"),

    // Logs
    [SETTING_LOG_FLUSH_RX] = H(LG "Log During RX",
                               "Write the log to flash "
                               "while receiving (a write can stall audio).",
                               "Off|On|At 50%|At 75%|At 90%"),
    [SETTING_LOG_PERIOD] = H(LG "Log Period",
                             "How often the log is "
                             "written.",
                             "1 s|5 s|15 s|60 s"),
    [SETTING_LOG_LEVEL] = H(LG "Log Level", "Least important line kept.",
                            "Error|Warning|Info|Debug"),
    [SETTING_LOG_RING] = H(LG "Log Buffer",
                           "RAM buffer of the log, used "
                           "from the next start.",
                           "1 KB|2 KB|4 KB|8 KB"),
    [SETTING_EVENT_LOG] = H(LG "Event Log",
                            "Keep a log of calls and "
                            "events in /log/events.bin.",
                            OFF_ON),

    [SETTING_MENU_MEMORY] = H(D "Menu memory",
                              "Going back up a menu returns to the "
                              "entry it was left from, instead of the "
                              "top.",
                              OFF_ON),
    [SETTING_TEXT_SCROLL] = H(D "Text scroll",
                              "How Up and Down move the text in Files > "
                              "View: by page, by line, or smoothly (held, "
                              "it keeps gliding).",
                              "Page|Line|Smooth"),
    [SETTING_SQL_STEP] = H(FM "Sql step",
                           "How far one press of Moni+Up or Down moves "
                           "the squelch.",
                           "1 dB|3 dB|6 dB"),
    [SETTING_SQL_AUTO_MARGIN] = H(FM "Auto margin",
                                  "Settings > FM > Auto sql listens for "
                                  "a second "
                                  "and puts the squelch this far above "
                                  "the loudest noise it heard.",
                                  "3 dB|6 dB|10 dB"),

    // Recorder
    [SETTING_REC_AUTO] = H(RC "Auto record",
                           "Records every over of the modes switched on "
                           "below into its own file, in this direction.",
                           "Off|RX|TX|Both"),
    [SETTING_REC_FM] = H(RC "Auto FM", "Auto record takes FM overs.", "Off|On"),
    [SETTING_REC_M17] = H(RC "Auto M17", "Auto record takes M17 overs.",
                          "Off|On"),
    [SETTING_REC_DMR] = H(RC "Auto DMR",
                          "Auto record takes DMR and DMR2 overs.", "Off|On"),
    [SETTING_REC_YSF] = H(RC "Auto YSF",
                          "Auto record takes System Fusion overs.", "Off|On"),
    [SETTING_REC_MANUAL_DIR] = H(RC "Manual",
                                 "What a recording started on the "
                                 "Recorder screen takes from the radio.",
                                 "RX|TX|Both"),
    [SETTING_REC_FM_FORMAT] = H(RC "FM format",
                                "Format of FM recordings. M17 and DMR are "
                                "always stored as received, never "
                                "re-encoded. Codec2 can be sent in M17, "
                                "AMBE+2 in DMR; WAV plays on a PC, in the "
                                "WAV format setting.",
                                "Codec2|AMBE+2|WAV|WAV ulaw"),
    [SETTING_REC_MEMO_FORMAT] = H(RC "Mic format",
                                  "Format of microphone memos. Codec2 can "
                                  "be sent in M17, AMBE+2 in DMR; WAV plays "
                                  "on a PC, in the WAV format setting.",
                                  "Codec2|AMBE+2|WAV|WAV ulaw"),
    [SETTING_REC_FM_TX] = H(RC "FM TX rec",
                            "Sends FM transmit audio through the "
                            "processor so own FM overs can be recorded, "
                            "as WAV, also when FM format is a codec. "
                            "FM mic gain still sets the level.",
                            "Off|On"),
    [SETTING_REC_RX_STOPS_PLAY] =
        H(RC "RX stops play",
          "A signal that starts during playback ends it; one already "
          "there when it began does not.",
          "Off|On"),
    [SETTING_REC_COMMIT] = H(RC "Commit",
                             "How often a recording is made safe on "
                             "flash while it runs.",
                             "At end|10 s|30 s|60 s"),
    [SETTING_REC_HANG] = H(RC "Hang",
                           "Silence that ends an auto recorded over.",
                           "1 s|2 s|5 s|10 s"),
    [SETTING_REC_MIN_FREE] = H(RC "Min free",
                               "Recording stops when less space than "
                               "this is left.",
                               "64 KB|256 KB|1 MB|4 MB"),
    [SETTING_TX_LOW_TRIM] = H(T "Low pwr trim",
                              "Power-control steps added to the 25, 10, 5 "
                              "and 1 mW levels, which are estimates: raise "
                              "it if they measure low, lower it if high.",
                              NULL),
    [SETTING_FREQ_TRIM] = H(T "Frequency trim",
                            "Correction of the frequency of the radio, "
                            "receiving and transmitting: raise it if the "
                            "radio is low. A step is 43 Hz at 433 MHz.",
                            NULL),
    [SETTING_KEY_F1] = H(AC "F1 short",
                         "What a short press of the side button F1 does on "
                         "the main screens. Default opens Messages, or "
                         "replays the last voice prompt when voice is on. "
                         "When F1 long is not Default, the "
                         "short action runs on release.",
                         KEY_ACTION_NAMES),
    [SETTING_CHANNEL_DIGITS] =
        H(AC "Channel digits",
          "Digits on the memory screen type the number of a channel: how long "
          "after the last one the radio goes there. Enter goes at once.",
          "2 s|1 s|4 s|Enter|Off"),
    [SETTING_VOLUME_LOCK] = H(AC "Volume lock",
                              "On keeps the volume the knob had then; "
                              "turning the knob changes nothing until "
                              "it is Off again. volume_lock is the "
                              "level, 1-255, 0 for the knob.",
                              NULL),
    [SETTING_KEY_F1_LONG] = H(AC "F1 long",
                              "What a long press of the side button F1 "
                              "does on the main screens. Default opens "
                              "Messages; Summary speaks what is set on "
                              "the channel.",
                              KEY_ACTION_NAMES),
    [SETTING_GPS_FORMAT] = H(G "Format",
                             "How the GPS screen shows the position; "
                             "Up and Down there change it too.",
                             "DD|DMS|UTM|MGRS"),
    [SETTING_GPS_TRIP_TO] = H(G "Trip bearing",
                              "Trip line of the GPS screen: bearing from "
                              "the start point (set with Enter) to here, "
                              "or from here back to it.",
                              "From start|To start"),
    [SETTING_GPX_LOG] = H(G "Track log",
                          "While the GPS has a fix, write the position "
                          "every period to /gpx/YYYYMMDD.gpx (UTC day).",
                          "Off|10 s|30 s|60 s"),
    [SETTING_GPS_SURVEY] = H(G "Signal log",
                             "While the GPS has a fix, write the position "
                             "and the signal level of the channel every "
                             "period to /signal/YYYYMMDD.csv (UTC day).",
                             "Off|2 s|5 s|15 s"),
    [SETTING_USB_SOUND_TX] = H(FM "USB TX",
                               "In FM, while the PC plays on the USB "
                               "sound card, PTT sends its audio instead "
                               "of the microphone. Auto also keys the "
                               "transmitter while the PC's audio is "
                               "above -40 dBFS, and lets go after the "
                               "quiet of USB VOX. An auto over ends at "
                               "the TX timer, or after 3 minutes when "
                               "the timer is off; it keys again only "
                               "after the audio went quiet.",
                               "Off|PTT|Auto"),
    [SETTING_USB_VOX_HANG] = H(FM "USB VOX",
                               "How long the PC's audio is quiet before "
                               "USB TX Auto stops transmitting, in steps "
                               "of 0.1 s. Short for packet modes, long for "
                               "voice.",
                               NULL),
    [SETTING_HOME_SCREEN] = H(D "Home screen",
                              "What the main screen shows large. Channel "
                              "is the name of the channel, on a VFO the "
                              "frequency. During a call both show the "
                              "caller larger.",
                              "Normal|Frequency|Channel"),
    [SETTING_BOOT_SCREEN] = H(D "Boot screen",
                              "What shows at power-on. Callsign shows it "
                              "large with the DMR ID. Picture shows "
                              "/config/boot.bmp from the radio's files. "
                              "Without it, or a callsign, the logo shows.",
                              "Logo|Callsign|Picture"),
    [SETTING_THEME] = H(D "Theme",
                        "UI colours. Custom uses the colours below; it "
                        "falls back to Default while its text is too "
                        "close to its background. Colour screens only.",
                        "Default|Dark|Light|Night|Mono|Custom"),
    [SETTING_THEME_BACKGROUND] =
        H(D "Bg colour",
          "Custom theme: colour of the screen background, and of "
          "the text on the selection bar.",
          PALETTE_NAMES),
    [SETTING_THEME_TEXT] = H(D "Text colour",
                             "Custom theme: colour of normal text and lines.",
                             PALETTE_NAMES),
    [SETTING_THEME_DIM] =
        H(D "Dim colour",
          "Custom theme: colour of greyed-out entries and separators.",
          PALETTE_NAMES),
    [SETTING_THEME_ACCENT] = H(
        D "Accent colour",
        "Custom theme: colour of titles, logo and key labels.", PALETTE_NAMES),
    [SETTING_THEME_HIGHLIGHT] =
        H(D "Select colour",
          "Custom theme: colour of the bar under the selected entry.",
          PALETTE_NAMES),
    [SETTING_THEME_WARNING] = H(
        D "Warn colour",
        "Custom theme: colour of warnings, errors and markers.", PALETTE_NAMES),
    [SETTING_THEME_BAR] = H(
        D "Bar colour", "Custom theme: colour of band scope and fox hunt bars.",
        PALETTE_NAMES),
    [SETTING_THEME_GOOD] =
        H(D "Good colour",
          "Custom theme: colour of full battery and the signal level.",
          PALETTE_NAMES),
    [SETTING_THEME_GRID] =
        H(D "Grid colour",
          "Custom theme: colour of empty cells of the band scope.",
          PALETTE_NAMES),
    [SETTING_POCSAG_RIC_FILTER] = H(PG "RIC filter",
                                    "Pages kept: All takes the own RIC, "
                                    "or every RIC without one; Listed "
                                    "also the RICs of " POCSAG_RICS_FILE ".",
                                    "All|Listed"),
    [SETTING_PAGER_RX] = H(PG "Pagers",
                           "Pages received: POCSAG at the baud rate set, "
                           "FLEX at any of its speeds. FLEX needs the "
                           "modified radio.",
                           "Both|POCSAG|FLEX"),
    [SETTING_POCSAG_COPIES] =
        H(PG "Merge copies",
          "Networks send a page several times. For so long after the last "
          "copy the same text to the same RIC is one page, and the best copy "
          "is kept.",
          "Off|30 s|2 min|5 min|15 min"),
    [SETTING_POCSAG_SAVE] = H(PG "Save pages",
                              "Each page kept is also added to "
                              POCSAG_PAGES_FILE " (date, time UTC, RIC, "
                              "name, function, text), so pages stay "
                              "after the list's 10 and after power off.",
                              "Off|On"),
    [SETTING_DMR_ALIAS_TX] = H(DX "Alias TX",
                               "Send the callsign as talker alias in the "
                               "embedded signalling of the calls. Off by "
                               "default.",
                               OFF_ON),
    [SETTING_DMR_RADIO_CHECK_REPLY] = H(DX "Radio check reply",
                                        "Answer a radio check addressed to "
                                        "this radio, which transmits. Off by "
                                        "default.",
                                        OFF_ON),
    [SETTING_DMR_CALL_ALERT_ACK] = H(DX "Call alert ack",
                                     "Acknowledge a call alert addressed to "
                                     "this radio, which transmits. Off by "
                                     "default.",
                                     OFF_ON),
    [SETTING_DMR_DATA_ACK] = H(DX "Data ack",
                               "Answer confirmed data packets addressed to "
                               "this radio, which transmits: received, or "
                               "which parts to send again. Without it the "
                               "sender repeats them. Off by default.",
                               OFF_ON),
    [SETTING_DMR_PREAMBLE] = H(DX "Preamble",
                               "Bursts of 60 ms sent before a data packet, "
                               "for radios that save battery between calls: "
                               "16 are one second. Not sent before an answer, "
                               "or within 3 s of other data.",
                               "Off|2|4|8|12|16|24|32"),
    [SETTING_DMR_PING_REPLY] = H(DX "Answer pings",
                                 "Answer the pings of other radios to this "
                                 "one, which transmits. With USB Network on "
                                 "the PC answers instead. Off by default.",
                                 OFF_ON),
    [SETTING_DMR_REPLY] = H(DX "Reply time",
                            "For this long after a call PTT answers it: the "
                            "caller of a private call, else the talkgroup. "
                            "After that it calls the channel's contact.",
                            "Off|3 s|5 s|10 s|20 s"),
    [SETTING_DMR_ADMIT] = H(DX "When busy",
                            "When PTT is refused: never, during a call on "
                            "the timeslot, or while any DMR signal is "
                            "received. An emergency is never refused.",
                            "Always send|Not in calls|Not on signal"),
    [SETTING_DMR_TONES] = H(DX "Call tones",
                            "Tones at the end of a call and when PTT is "
                            "refused; All adds one when the transmission "
                            "starts.",
                            "Off|End, refused|All"),
    [SETTING_USB_NET_TX] = H(DX "USB net TX",
                             "What USB Network sends from the PC to other "
                             "radios, in a DMR or M17 channel: nothing, "
                             "packets sent once, or confirmed ones, which "
                             "are repeated until the other radio answers. "
                             "Off by default.",
                             "Off|On|Confirmed"),
    [SETTING_DMR_UDP_COMPRESS] = H(DX "UDP compress",
                                   "Shorter headers for the UDP packets a PC "
                                   "sends to other radios, one or two bursts "
                                   "less each. Auto leaves the ports of text "
                                   "and location services alone. In M17 the "
                                   "contents get shorter too. The other "
                                   "radio has to know them. Off by default.",
                                   "Off|Auto|All"),
    [SETTING_DMR_EMERGENCY] = H(DX "Emergency",
                                "What the Emergency key action (Settings > "
                                "Accessibility > F1) sends: the alarm, "
                                "or also the emergency bit in the calls "
                                "until it is pressed again. Off by default.",
                                "Off|Alarm|Alarm+calls"),
    [SETTING_DMR_CC_FINDER] = H(DX "CC finder",
                                "Receive any colour code and show the colour "
                                "code of the signal heard.",
                                OFF_ON),
    [SETTING_MESH_RELAY] = H(SS "Mesh relay",
                             "Rebroadcast mesh messages of other stations "
                             "after a random delay. This transmits.",
                             OFF_ON),
    [SETTING_MESH_ACK] = H(SS "Mesh ACK",
                           "Answer mesh messages addressed to this radio "
                           "that ask an acknowledgement. This transmits.",
                           OFF_ON),
    [SETTING_MESH_TTL] = H(SS "Mesh hops",
                           "How many relays may forward the mesh "
                           "messages this radio sends, 1 to 7.",
                           NULL),
    [SETTING_PTT_TEXT] = H(SS "Text PTT",
                           "PTT in RTTY, POCSAG and CW. Compose: opens a "
                           "new message for the mode. Send last: sends "
                           "again the last message sent in the mode, or "
                           "opens a new one if there is none.",
                           "Compose|Send last"),
    [SETTING_SSTV_TX_MODE] = H(SS "SSTV TX",
                               "Mode SSTV pictures are sent in. Seconds a "
                               "picture takes: Martin M1 114, M2 58, Robot "
                               "36 and 72 as named, Scottie S1 110, S2 71, "
                               "SC2-180 182, PD about the number in the "
                               "name.",
                               "Martin M1|Robot 36|Robot 72|Scottie S1|"
                               "Scottie S2|Martin M2|PD50|PD90|PD120|PD160|"
                               "PD180|PD240|PD290|SC2-180"),
    [SETTING_AUDIO_RATE] = H(RC "Audio rate",
                             "Sample rate of WAV recordings and of the "
                             "USB sound card's recording stream. Codec2 "
                             "files and everything transmitted stay at "
                             "8 kHz. WAV files of 8 and 16 kHz play at "
                             "their own rate; other rates are refused. "
                             "16 kHz doubles the size of WAV files.",
                             "8 kHz|16 kHz"),
    [SETTING_USB_SOUND_SPK] = H(FM "USB spk",
                                "While the PC plays on the USB sound "
                                "card and the radio receives, its audio "
                                "comes out of the speaker. A received "
                                "signal, a voice prompt or a playback "
                                "takes the speaker over; nothing plays "
                                "during TX.",
                                "Off|On"),
    [SETTING_USB_SOUND_48K] = H(FM "USB 48k",
                                "The USB sound card runs at the rate "
                                "the audio runs at, 8 kHz here (or the "
                                "recorder's rate), so the radio "
                                "resamples nothing. 48k shows 48 kHz "
                                "both ways, for PC software that will "
                                "not take another rate. A change "
                                "reconnects the USB port.",
                                "Off|On"),
    [SETTING_REC_WAV_FORMAT] = H(RC "WAV format",
                                 "How WAV recordings store the sound. "
                                 "16-bit is full quality; ADPCM is a "
                                 "quarter of the size, mu-law half, both "
                                 "close to it for speech. Playback reads "
                                 "all three; the USB sound card stays "
                                 "16-bit.",
                                 "16-bit|ADPCM|mu-law"),
    [SETTING_FILE_RX] = H(XF "File receive",
                          "On: files sent to this radio's DMR ID are saved "
                          "in /inbox, and the radio answers each chunk, "
                          "which transmits. Files sent to a talkgroup "
                          "are saved too, without an answer. Off: it never "
                          "answers.",
                          "Off|On"),
    [SETTING_SHARE_SPARE] = H(XF "Group spare",
                              "How much more is sent with a file for a "
                              "talkgroup, for the radios to replace what they "
                              "miss, as none can ask for it again. More takes "
                              "longer.",
                              "25 %|50 %|100 %"),
    [SETTING_BATTERY_TRIM] = H(D "Battery trim",
                               "Added to the battery voltage read, in "
                               "10 mV steps, so the voltage and the charge "
                               "match a meter at the battery terminals.",
                               NULL),
    [SETTING_SCOPE_PEAKS_OFF] = H(SF "Peaks",
                                  "Peak hold markers on the scope bars; "
                                  "Peak fall sets how they drop.",
                                  "Shown|Off"),
    [SETTING_SCOPE_CAPTURE] = H(SF "Auto listen",
                                "The scope stops and listens on a signal "
                                "this far above the noise, and moves on "
                                "after the scan hang time.",
                                "Off|10 dB|15 dB|20 dB"),
    [SETTING_USB_SOUND] = H(FM "USB sound",
                            "A USB sound card next to the serial port, for "
                            "fldigi, WSJT-X or Direwolf. It "
                            "records the received audio or the microphone. "
                            "On a change the USB port reconnects, so the "
                            "serial port closes for a moment.",
                            "Off|Radio|Mic"),

    // Storage
    [SETTING_CSV_MERGE] = H(NULL,
                            "What an import of channels.csv and "
                            "contacts.csv does with a record the file "
                            "leaves out (USB Files, rtxctl.py config "
                            "import).",
                            "Mirror (it is deleted)|Merge (it stays)"),
    [SETTING_USB_FILES_EXIT] = H(ST "USB Files End",
                                 "USB Files ends with "
                                 "Back on the radio, or when the PC closes "
                                 "the device.",
                                 "Back|PC Close"),
    // Scripts
    [SETTING_SCRIPT_TX] = H(SR "May transmit",
                            "Let the scripts on the radio transmit, within "
                            "the limits below. Receive only channels stay so.",
                            OFF_ON),
    [SETTING_SCRIPT_BOOT] = H(SR "At power-on",
                              "Start the scripts of /scripts/autostart.txt. A "
                              "key held at power-on skips them.",
                              OFF_ON),
    [SETTING_SCRIPT_TX_TIME] = H(SR "Longest TX",
                                 "When a transmission of a script is ended.",
                                 "5 s|10 s|30 s|1 min|2 min|3 min"),
    [SETTING_SCRIPT_TX_SHARE] = H(SR "Share",
                                  "How much of the time scripts may be on the "
                                  "air. It is counted over five minutes.",
                                  "1 %|5 %|10 %|25 %|50 %"),
    [SETTING_SCRIPT_TX_LOW] = H(SR "From MHz",
                                "Lowest frequency scripts may transmit on, "
                                "Hz.",
                                NULL),
    [SETTING_SCRIPT_TX_HIGH] = H(SR "To MHz",
                                 "Highest frequency scripts may transmit on, "
                                 "Hz.",
                                 NULL),
    // USB Network
    [SETTING_NET_SERVICES] = H(NW "Services",
                               "What the radio itself answers on USB Network: "
                               "nothing, the page of the radio, or also the "
                               "test services. By radio: see Answer by "
                               "radio.",
                               "Off|Page|Page, test"),
    [SETTING_NET_CHANGE] = H(NW "Page may change",
                             "Let the page of the radio change the frequency, "
                             "the mode and some settings, and keep messages. "
                             "It needs the password and never transmits.",
                             OFF_ON),
    [SETTING_NET_PASSWORD] = H(NW "Password",
                               "Password for the radio on USB Network, 6 to "
                               "20 characters. Without one the network only "
                               "reads the status. Kept here as text, like the "
                               "PIN: do not use one that is used elsewhere.",
                               NULL),
    [SETTING_NET_AIR] =
        H(NWA "Answer",
          "The services also answer other stations over DMR and M17 data. "
          "The radio then TRANSMITS BY ITSELF, also with nobody near it, "
          "whenever a station asks its DMR ID. USB Network need not be open; "
          "while it is, see While PC is on.",
          OFF_ON),
    [SETTING_NET_AIR_CHANGE] =
        H(NWA "Changes",
          "Take forms of the web page by radio too. Page may change has to be "
          "on as well. Everyone hears what is sent.",
          OFF_ON),
    [SETTING_NET_AIR_HOSTLINK] =
        H(NWA "Host link",
          "Let who knows the password read the radio with rtxctl by radio, "
          "and change its channel. It never transmits, starts the bootloader "
          "or writes the flash.",
          OFF_ON),
    [SETTING_NET_AIR_ERRORS] =
        H(NWA "Refusals",
          "Also answer by radio that a port is closed. Off: silence.",
          OFF_ON),
    [SETTING_NET_AIR_KNOWN] =
        H(NWA "Contacts only",
          "By radio answer only DMR IDs that are in the contacts. An ID is "
          "easily forged: this saves time on the air, it protects nothing.",
          OFF_ON),
    [SETTING_NET_AIR_TIME] =
        H(NWA "Longest answer",
          "When a transmission of the services is ended.",
          "5 s|10 s|30 s|1 min|2 min|3 min"),
    [SETTING_NET_AIR_SHARE] =
        H(NWA "Share of time",
          "How much of the time the services and the answers to pings may be "
          "on the air, counted over five minutes. After that: silence.",
          "1 %|5 %|10 %|25 %|50 %"),
    [SETTING_NET_ADDRESS] =
        H(NW "Addresses",
          "IP addresses on USB Network. 10.184: private, 10.184 and the end "
          "of the ID. 12.ID: radio N is 12.N, as DMR radios do, not for a PC "
          "that needs 12.x. Own: the own address, others from the file "
          "/config/hosts.txt. "
          "On the air it is 12.ID always. From the next start of USB Network.",
          "10.184|12.ID|Own"),
    [SETTING_NET_IP] =
        H(NW "Own IP",
          "Address of the PC with Addresses on Own, like 44.1.2.3/24. Any is "
          "taken; 44.x is for licensed amateurs who were given it. The radio "
          "itself is the last one of that network. * is the dot, # the slash.",
          NULL),
    [SETTING_NET_PAGE(NET_PAGE_POSITION)] =
        H(NWP "Position",
          "Show the GPS position on the web page. Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_MESSAGES)] =
        H(NWP "Messages",
          "Show the messages received and sent on the web page. Needs the "
          "password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_CALLS)] =
        H(NWP "Calls",
          "Show the stations heard and the calls on the web page. Needs the "
          "password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_LOG)] =
        H(NWP "Event log",
          "Show the event log on the web page. Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_CONTACTS)] =
        H(NWP "Contacts",
          "Show the contacts on the web page. Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_CHANNELS)] =
        H(NWP "Channels",
          "Show the channels on the web page.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_RECORDINGS)] =
        H(NWP "Recordings",
          "Show the recordings on the web page. Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_PICTURES)] =
        H(NWP "Pictures",
          "Show the SSTV pictures on the web page. Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_DETAILS)] =
        H(NWP "Battery, memory",
          "Show the battery and the memory in use on the web page.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_SCRIPTS)] =
        H(NWP "Scripts",
          "Show the scripts and their log on the web page. Needs the "
          "password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_WWW)] =
        H(NWP "Folder www",
          "Show the pages in the folder www on the web page.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_BOARD)] =
        H(NWP "Board",
          "Show the message board on the web page.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_CONFIG)] =
        H(NWP "Radio settings",
          "Show the frequency, the mode and the settings on the web page. "
          "Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_RUN)] =
        H(NWP "Page scripts",
          "Show what a script in the folder www writes on the web page. Needs "
          "the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_FILES)] =
        H(NWP "All files",
          "Show all files but the settings and keys on the web page. Needs "
          "the password.",
          OFF_ON),
    [SETTING_SAT_DOPPLER] = H(MT "Track shift",
                              "Frequency correction for the speed of a "
                              "station in space, while the radio keeps track "
                              "of it: when it receives, or also when it "
                              "transmits.",
                              "Off|RX|RX+TX"),
    [SETTING_SAT_PICTURE] =
        H(MT "Track pictures",
          "Each change of the frequency leaves a gap in an SSTV picture being "
          "received. While there is one the frequency is changed only when it "
          "is off by this much.",
          "500 Hz|1000 Hz|2000 Hz|Never"),
    [SETTING_SAT_MIN_ELEVATION] = H(MT "Lowest track",
                                    "A station in space that rises less high "
                                    "than this is not listed.",
                                    "0|5|10|15|20|25|30|35|40|45"),
    [SETTING_RADAR_COURSE_UP] = H(MT "Top of map",
                                  "What is at the top of the map of APRS "
                                  "stations: N, or the direction the radio "
                                  "goes in.",
                                  "N|Direction"),
    [SETTING_GPS_FIXED] = H(MT "Own position",
                            "Without GPS, use the position stored in the "
                            "radio, for what the screen shows. Send own "
                            "position decides if it is sent.",
                            OFF_ON),
    [SETTING_GPS_FIXED_SEND] = H(MT "Send own position",
                                 "Without GPS, APRS beacons and DMR send the "
                                 "position stored in the radio too, for a "
                                 "radio that stays in one place. Everybody "
                                 "can read it.",
                                 OFF_ON),
    [SETTING_GPS_FIXED_LAT] = H(NULL,
                                "The stored position, N. Set it in More "
                                "tools.",
                                NULL),
    [SETTING_GPS_FIXED_LON] = H(NULL,
                                "The stored position. Set it in More tools.",
                                NULL),
    [SETTING_CONVERTER_ON] = H(MT "Display offset",
                               "The radio shows and speaks every "
                               "frequency with an offset, for a device "
                               "before the radio that moves the band. The "
                               "offset is set in More tools.",
                               OFF_ON),
    [SETTING_CONVERTER_OFFSET] = H(NULL,
                                   "Added to the frequency of the radio when "
                                   "it is shown, in steps of 100 Hz. Set it "
                                   "in More tools.",
                                   NULL),
    [SETTING_CONVERTER_TX] = H(MT "TX with offset",
                               "Transmit also while the display offset is "
                               "on. Off protects the device before the radio "
                               "from its power.",
                               OFF_ON),
    [SETTING_RX_BASS] = H(MT "Audio low",
                          "Low tones of received voice, in steps of 3 dB. FM "
                          "voice then goes through the radio's filter, but "
                          "not while the audio is recorded.",
                          NULL),
    [SETTING_RX_MID] = H(MT "Audio 1 kHz",
                         "Tones about 1000 Hz of received voice, in steps of "
                         "3 dB.",
                         NULL),
    [SETTING_RX_TREBLE] = H(MT "Audio high",
                            "High tones of received voice, in steps of 3 dB.",
                            NULL),
    [SETTING_RX_NOTCH] = H(MT "Tone filter",
                           "Takes a tone that does not stop out of received "
                           "voice: the one at the set frequency, or the "
                           "strongest found.",
                           "Off|Manual|Auto"),
    [SETTING_RX_NOTCH_HZ] = H(MT "Tone filter Hz",
                              "Frequency of the manual tone filter.", NULL),
    [SETTING_SCHEDULE_ALERT] = H(MT "Alarm",
                                 "What the radio does at each time set in a "
                                 "file on the radio: show its text, and with "
                                 "Beep also a tone.",
                                 "Off|Screen|Beep"),
    [SETTING_SCHEDULE_TUNE] = H(MT "Tune on alarm",
                                "At each time set in the file, go to the "
                                "channel given there, and back after it. "
                                "Nothing is transmitted while there. Enter "
                                "stays there, Esc goes back.",
                                OFF_ON),
    [SETTING_REC_MISSED] = H(MT "No answer",
                             "Calls to the own ID or callsign that get no "
                             "answer: a list of them, and their number on the "
                             "screen. With Record each call to this radio "
                             "is also recorded. It needs the event log.",
                             "Off|List|Record"),
    [SETTING_CW_TRAIN_SPEED] = H(MT "CW speed",
                                 "Speed of the CW letters of More tools, in "
                                 "words per minute (WPM).",
                                 "8|12|16|24"),
    [SETTING_CW_TRAIN_LESSON] = H(MT "CW letters",
                                  "How many letters the CW of More tools has: "
                                  "1 is the first two, each step adds one.",
                                  NULL),
    [SETTING_MSG_REPEAT] =
        H(SS "Repeat",
          "How often a DMR or APRS message is sent again, each time after a "
          "longer time, until the other radio answers that it has it. "
          "For APRS the radio stays in that mode until then.",
          "Off|2|3|5"),
    [SETTING_DMR_ROAM] =
        H(DX "Search repeater",
          "When the DMR repeater of the channel is not heard for this long, "
          "listen for the other repeaters of the zone with its contact, and "
          "stay on the strongest one.",
          "Off|10 s|30 s|1 min|2 min|5 min|10 min"),
    [SETTING_DMR_ROAM_WAKE] =
        H(DX "Open repeater",
          "With Search repeater, transmit a short burst to each repeater "
          "before the radio listens, so that it answers. It is sent once a "
          "minute or less often, never on a busy channel. Off by default.",
          OFF_ON),
    [SETTING_DMR_POSITION_TX] = H(
        DX "Send position",
        "Send the own GPS position within DMR voice calls: radios that know "
        "it show where this radio is. Everyone on the channel receives it. Off by "
        "default.",
        OFF_ON),
    [SETTING_DMR_VOICE_LEVEL] =
        H(DX "Voice level",
          "Volume of the DMR calls received: as sent, set by the radio so "
          "that every caller is as loud as the others, or always lower or "
          "stronger by some dB.",
          "As sent|Auto|-6 dB|+6 dB|+12 dB"),
    [SETTING_YSF_DGID_TX] =
        H(YS "TX group",
          "Group number of the System Fusion calls sent, 0 to 99. Some "
          "repeaters select what they connect to by it; 0 is the default.",
          NULL),
    [SETTING_YSF_DGID_RX] =
        H(YS "RX group",
          "Receive only the System Fusion calls with this group number. With "
          "0 all of them are heard.",
          NULL),
    [SETTING_OOK_RX] = H("Settings > OOK Remotes > Receive",
                         "The mode OOK also receives remotes and lists them.",
                         OFF_ON),
    [SETTING_OOK_RX_LEVEL] = H("Settings > OOK Remotes > RX level",
                               "How much noise the OOK receiver takes with a "
                               "signal: 0 is the least, 9 the longest reach.",
                               NULL),
    [SETTING_PARROT] = H(RL "Repeat voice",
                         "Each over received is recorded and sent again when "
                         "the channel is quiet. With Until off this ends with "
                         "the power. It transmits by itself.",
                         "Off|Until off|Always"),
    [SETTING_PARROT_PAUSE] = H(RL "Wait",
                               "Time from the end of an over until it is "
                               "sent again.",
                               "0.5 s|1 s|2 s|5 s"),
    [SETTING_PARROT_ID] = H(RL "CW ID",
                            "In FM, send the callsign in CW after the first "
                            "over sent again, then every 10 minutes.",
                            OFF_ON),
    [SETTING_RELAY_TIME] = H(RL "Longest TX",
                             "When a transmission is ended that sends again "
                             "what was received.",
                             "5 s|10 s|30 s|1 min|2 min|3 min"),
    [SETTING_RELAY_SHARE] = H(RL "Share of time",
                              "How much of the time the radio may send again "
                              "what it received. It is counted over five "
                              "minutes.",
                              "1 %|5 %|10 %|25 %|50 %"),
    [SETTING_HOTSPOT_TX] = H(RL "Hotspot TX",
                             "Transmit what a hotspot program on the PC "
                             "sends with rtxctl mmdvm. It transmits by "
                             "itself, within Longest TX and Share of time.",
                             OFF_ON),
    [SETTING_GATEWAY] = H(RL "Repeat text",
                          "Each message received is sent again in another "
                          "mode, to the contact with the name Relay. The "
                          "radio changes the mode for it. It transmits by "
                          "itself.",
                          "Off|Until off|Always"),
    [SETTING_GATEWAY_CHANNEL] = H(RL "Text channel",
                                  "Number of the memory channel the messages "
                                  "are sent again on. 0 is the frequency in "
                                  "use. DMR needs a channel.",
                                  NULL),
    [SETTING_REMOTE_STATUS] =
        H("Tools > Status by radio > Answer",
          "The answer to another radio that asks over DMR or M17 "
          "data. Status: the mode and the time. All: also battery and "
          "position, to who knows the network password. The radio then "
          "transmits by itself, and everyone hears the position.",
          "Off|Status|All"),
    [SETTING_MSG_ENCRYPT] =
        H("Messages > Settings > Private text",
          "Text over M17 and DMR to a contact with a key is sent so "
          "that only who has the key can read it, or not at all. Off: all "
          "in clear. Warning: by law amateurs may almost never do this.",
          OFF_ON),
    [SETTING_NET_DNS] =
        H(NW "Name search",
          "IP address of who finds the address of a name for the radio, like "
          "9.9.9.9. Empty: the PC is asked. By radio it is a station, as a "
          "DMR ID or an address; without one only addresses are used by radio.",
          NULL),
    [SETTING_NET_WAY] =
        H("Tools > Web pages > Network",
          "How the network tools of the radio reach others. Radio: other "
          "stations over DMR and M17 data, which TRANSMITS. PC: through the "
          "USB port, if the PC lets the radio use its network.",
          "Radio|PC"),
    [SETTING_NET_PAGE(NET_PAGE_APRS)] =
        H(NWP "APRS stations",
          "Show the APRS stations heard on the web page, and with Position on "
          "how far they are. Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_POCSAG)] =
        H(NWP "Pager messages",
          "Show the last pager messages received on the web page. Needs the "
          "password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_SENSORS)] =
        H(NWP "Sensors, remotes",
          "Show the sensors and remotes heard in the mode OOK on the web "
          "page. Needs the password.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_SONDE)] =
        H(NWP "Weather balloons",
          "Show the weather balloons heard in the mode SONDE on the web page.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_WARNINGS)] =
        H(NWP "Weather warnings",
          "Show the weather warnings received on the web page.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_SIGNAL)] =
        H(NWP "Signal",
          "Show the signal of the last minutes on the web page as a line, and "
          "the band scope while it is open.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_SATELLITES)] =
        H(NWP "Satellites",
          "Show when the satellites of the folder sat are up next on the web "
          "page. Needs the password: the times say where the radio is.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_CHAT)] =
        H(NWP "Chat",
          "A chat room on the web page, for any number of people. Who may "
          "write there: see Writing.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_GAMES)] =
        H(NWP "Games",
          "Two little games on the web page.",
          OFF_ON),
    [SETTING_NET_PAGE(NET_PAGE_ABOUT)] =
        H(NWP "About",
          "Show the model, the firmware, the callsign and the number of "
          "guests on the web page.",
          OFF_ON),
    [SETTING_NET_WRITE] =
        H(NW "Writing",
          "In the chat room and on the board of the web page. Password: who "
          "knows it. Everyone: EVERYONE ON THE NETWORK reads and writes there "
          "without the password. Nobody can transmit or change the radio "
          "with it.",
          "Nobody|Password|Everyone"),
    [SETTING_NET_EDIT] =
        H(NW "Edit files",
          "Edit text files up to 8000 bytes on the web page, at the cable "
          "only. It needs the password, Page may change, and All files in Web "
          "pages.",
          OFF_ON),
    [SETTING_NET_AIR_WRITE] =
        H(NWA "Writing",
          "As Writing of USB Network, for stations that open the web "
          "page by radio. Each page they open is transmitted.",
          "Nobody|Password|Everyone"),
    [SETTING_OVER_REPORT] =
        H(MT "Over report",
          "After each reception show on the main screen how long it was, and "
          "its average and strongest level: for this time, or until the next "
          "one ends. It needs the event log.",
          "Off|5 s|10 s|Next over"),
    [SETTING_ROLL_QUIET] =
        H(MT "Quiet stations",
          "Net control marks a station that was not heard for this long. "
          "Heard are callsigns and DMR IDs of the event log, and what you "
          "mark by hand.",
          "Off|5 min|10 min|15 min|30 min|60 min"),
    [SETTING_DUAL_LIST] =
        H(DW "DW list",
          "Number of a scan list. Dual watch also looks at its channels, 16 "
          "at most. The PTT never transmits on them. 0: no list.",
          NULL),
    [SETTING_DUAL_ROUND] =
        H(DW "DW look at",
          "With a list: one channel at each interval, in turn, or all of them "
          "at once. All misses less there, and more on the side shown.",
          "One|All"),
    [SETTING_SHORTCUTS] =
        H(MT "Shortcuts",
          "Where a digit runs what Tools > More tools > Shortcuts gave it: in "
          "the main menu, and also held on the main screens. A digit without "
          "a shortcut does what it always did.",
          "Off|Menu|Menu and held"),
    [SETTING_ZONE_AUTO] =
        H(MT "Zone by place",
          "When the radio comes into the area of a zone, given in Tools > "
          "More tools > Zone places: ask to use the zone, or switch to it by "
          "itself from the memory screen. It needs the GPS or an own "
          "position.",
          "Off|Ask|Switch"),
    [SETTING_MIC_COMP] =
        H(T "Mic compressor",
          "Raise a quiet voice and lower a loud one before it is sent, in FM, "
          "M17, DMR and Fusion. Noise in the pauses is not raised.",
          "Off|Light|Medium|Strong"),
    [SETTING_LONE_TIME] =
        H(LW "Ask after",
          "Timer for somebody alone: after this time without a key or the PTT "
          "the radio asks for one, then counts down, then sounds the alarm. "
          "Not with the knob off.",
          "Off|5 min|10 min|15 min|30 min|45 min|1 hour|2 hours"),
    [SETTING_LONE_ANSWER] =
        H(LW "Answer in",
          "Time for the answer, with a beep every 5 s. After it 30 s are "
          "counted down on the whole screen, with a beep each second.",
          "30 s|1 min|2 min|5 min"),
    [SETTING_LONE_ALARM] =
        H(LW "Alarm (TX)",
          "What the alarm does besides the siren. DMR: TRANSMITS the "
          "emergency, which has to be on in DMR Extras. APRS: TRANSMITS an "
          "SOS beacon each minute. Only while the radio is in that mode, on "
          "the channel in use, and where it may transmit.",
          "Siren only|DMR emergency|APRS emergency"),
    [SETTING_SAME_PLACES] =
        H(SE "Warn counties",
          "Only warnings for these counties: five digits each, the state and "
          "the county (FIPS), such as 39173, one after the other. 39000 is "
          "the whole state. Empty: all. Warnings for the whole country, and "
          "those received badly, always count.",
          NULL),
    [SETTING_SAME_SOUND] =
        H(SE "Warn sound",
          "Sound for a warning that is shown, with the volume of the beeps.",
          "Off|Beeps|Siren 10 s"),
    [SETTING_NET_READ_PASSWORD] =
        H(NW "Read password",
          "A second password for others, 6 to 20 characters: who logs in with it "
          "sees what the password shows, and changes nothing. It counts only "
          "while Password is set. Empty: there is none.",
          NULL),
    [SETTING_MSG_NOTICE] =
        H(SS "Notice",
          "A box on the screen with the sender and the start of each message "
          "received, call alerts too. The key that closes it does nothing "
          "else.",
          "Off|10 s|Until a key"),
    [SETTING_MSG_SOUND] =
        H(SS "Sound", "A tone for each message received.", OFF_ON),
    [SETTING_RX_ALL] =
        H(AM "Receive all",
          "On an FM or digital voice channel, find out which mode is received "
          "and play it: FM, DMR, M17, System Fusion, NXDN, D-STAR, P25. The "
          "PTT always sends in the mode of the channel. The first half second "
          "of an over is lost. Not with VOX, Dual watch or the parrot.",
          OFF_ON),
    [SETTING_RX_ALL_HOLD] =
        H(AM "Keep mode",
          "After an over, wait this long for another one in the same mode. "
          "Then it is not cut off at the start.",
          "1 s|3 s|5 s|10 s"),
    [SETTING_RX_ALL_FM] =
        H(AM "FM after",
          "A signal in which no digital mode is found after this time is "
          "played as FM. Off: only digital modes are received.",
          "Off|0.5 s|1 s|2 s"),
    [SETTING_VOLUME_FINE] =
        H(AC "Volume steps",
          "0.5 dB gives three times the steps, with a second gain of the audio "
          "chip. If the volume then goes up and down by turns, take 1.5 dB and "
          "tell us.",
          "1.5 dB|0.5 dB"),
    [SETTING_VOLUME_RANGE] =
        H(AC "Volume range",
          "From the loudest to the quietest volume. A smaller range is finer "
          "to the hand: the loudest stays, the quietest is louder. Fully down "
          "is always off.",
          "91 dB|60 dB|45 dB|30 dB"),
    [SETTING_VOLUME_LOW] =
        H(AC "Volume low half",
          "For when the knob is loud near off and quietest in the middle: "
          "Reversed turns the low half of the gains round.",
          "As before|Reversed"),
    [SETTING_MSG_MODES] =
        H(SS "Mode list",
          "New Message shows the usual modes and the others behind More modes, "
          "or all in one list.",
          "Short|All"),
    [SETTING_MSG_ROWS] =
        H(SS "Inbox rows",
          "Two lines: who and when, below it the text. One line: who and the "
          "start of the text, twice as many messages on the screen.",
          "2 lines|1 line"),
    [SETTING_FILE_RETRY] =
        H(XF "After a break",
          "When the other radio is no longer heard while a file is sent, ask "
          "it again every 40 s for this long, and go on where it stopped. "
          "TRANSMITS by itself meanwhile.",
          "Stop|5 min|15 min|60 min"),
    [SETTING_NET_SHELL] =
        H(NW "Command line",
          "Take commands as text from the network, on port 23. It needs the "
          "password. Safe: the password itself is never sent. Password: it "
          "may also be sent as text, and EVERYONE WHO LISTENS CAN READ IT. By "
          "radio it only reads, and only with Answer on.",
          "Off|Safe|Password"),
    [SETTING_NET_CHAT] =
        H(NW "Group messages",
          "Port 87 takes lines of text from everyone on the network and sends "
          "each to all the others, also to the chat of the web page. By "
          "radio only with Answer on: then the radio TRANSMITS BY ITSELF what "
          "others write.",
          OFF_ON),
    [SETTING_NET_AIR_USB] =
        H(NWA "While PC is on",
          "Who answers other stations while USB Network is open. PC: the PC "
          "alone. Services: the radio on the ports of its services, the PC on "
          "all others. Second ID: the radio has a DMR ID of its own for "
          "this, also without the PC. Only with Answer on.",
          "PC|Services|Second ID"),
    [SETTING_NET_AIR_ID] =
        H(NWA "Second ID",
          "Another DMR ID, which only the network services of the radio use. "
          "Never use the ID of another station. 0: none.",
          NULL),
    [SETTING_NXDN_RATE] =
        H(NX "Rate",
          "Bits per second of NXDN: 4800 in 6.25 kHz or 9600 in 12.5 kHz. "
          "Both stations need the same.",
          "4800|9600"),
    [SETTING_NXDN_RX_RAN] =
        H(NX "RX RAN",
          "Receive only the NXDN calls with this access number. With 0 all of "
          "them are heard. The number of a channel comes first.",
          NULL),
    [SETTING_NXDN_TX_RAN] =
        H(NX "TX RAN",
          "Access number of the NXDN calls sent, 0 to 63. A repeater needs "
          "its own. The number of a channel comes first.",
          NULL),
    [SETTING_NXDN_ID] =
        H(NX "Own ID",
          "Your NXDN unit ID, 1 to 65519. With 0 the radio does not transmit "
          "in NXDN.",
          NULL),
    [SETTING_NXDN_DEST] =
        H(NX "Call to",
          "Whom the PTT calls in NXDN on a channel without a contact: a group "
          "or a unit, 65535 for everyone.",
          NULL),
    [SETTING_NXDN_PRIVATE] =
        H(NX "Call type",
          "Whether the ID to call is a group or one unit.", "Group|Private"),
    [SETTING_DSTAR_TX] =
        H(DS "Transmit",
          "Whether the PTT sends voice in D-STAR. It needs your callsign, "
          "Settings > M17 > Callsign.",
          "Off|On"),
    [SETTING_DSTAR_SUFFIX] =
        H(DS "Suffix",
          "Up to four letters sent after your callsign in D-STAR, such as the "
          "name of the radio.",
          NULL),
    [SETTING_DSTAR_UR] =
        H(DS "Call to",
          "The station called in D-STAR, CQCQCQ for everyone. Repeaters take "
          "commands here as well.",
          NULL),
    [SETTING_DSTAR_RPT1] =
        H(DS "RPT1",
          "Callsign of the D-STAR repeater you use, its letter in the eighth "
          "place. Empty: direct, without a repeater.",
          NULL),
    [SETTING_DSTAR_RPT2] =
        H(DS "RPT2",
          "Where the D-STAR repeater sends the call: another one, or the "
          "gateway with G in the eighth place. Empty: the same repeater.",
          NULL),
    [SETTING_DSTAR_TEXT] =
        H(DS "Message",
          "A text of up to 20 letters sent along with the voice in D-STAR.",
          NULL),
    [SETTING_BATTERY_LOG] =
        H(MT "Battery log",
          "Writes the time, the voltage and the charge to /log/battery.csv "
          "each minute. The page Battery shows the last day without it.",
          OFF_ON),
    [SETTING_NIGHT_MODE] =
        H(D "Night theme on",
          "Changes to the night theme and back by itself: between two hours, "
          "or from sunset to sunrise at the position of the GPS or the fixed "
          "one. The clock must be set.",
          "Off|By the clock|By the sun"),
    [SETTING_NIGHT_THEME] =
        H(D "Night theme",
          "Colours used at night, when Night theme on is not Off.",
          "Default|Dark|Light|Night|Mono|Custom"),
    [SETTING_NIGHT_FROM] =
        H(D "Night from",
          "Local hour at which the night theme starts. By the sun it counts "
          "only without a position.",
          NULL),
    [SETTING_NIGHT_TO] =
        H(D "Night to",
          "Local hour at which the night theme ends. By the sun it counts "
          "only without a position.",
          NULL),
    [SETTING_SAFE_START] =
        H("Settings > Security > Safe power on",
          "For a while after power on. No TX: only the PTT key transmits; no "
          "beacons, answers, messages, VOX or PC. Quiet: the volume is "
          "limited. The PTT key ends it.",
          "Off|No TX|Quiet|Both"),
    [SETTING_SAFE_START_TIME] =
        H("Settings > Security > Safe for",
          "How long the safe power on lasts.",
          "10 s|30 s|1 min|2 min|5 min"),
    [SETTING_SAFE_START_VOLUME] =
        H("Settings > Security > Safe volume",
          "Highest volume while the safe power on is quiet. The volume lock "
          "is not limited.",
          "10 %|25 %|50 %"),
    [SETTING_IDLE_OFF] =
        H("Settings > Security > Off when idle",
          "The radio goes off after this long without a key, the PTT, the "
          "volume knob, a transmission or the PC. A beep and a line on the "
          "screen come one minute before. If it starts again by itself, this "
          "radio cannot do it: choose Off.",
          "Off|10 min|30 min|1 h|2 h|4 h|8 h"),
    [SETTING_IDLE_OFF_RX] =
        H("Settings > Security > Signals count",
          "A signal received keeps the radio on too, as a key does.",
          OFF_ON),
    [SETTING_FOX_EAR] =
        H(SF "Fox direction",
          "On: a tone without pauses in place of the beeps, for turning with "
          "an antenna. It uses the whole pitch range for the strongest and "
          "the weakest signal of the last seconds, so small changes are heard "
          "too. 2 on the fox hunt screen switches it.",
          OFF_ON),
    [SETTING_FOX_HISTORY] =
        H(SF "Fox history",
          "Time the history of the level shows; * on the fox hunt screen "
          "opens it. A change starts it again.",
          "1 min|5 min|15 min|60 min"),
    [SETTING_FOX_LOG] =
        H(SF "Fox log",
          "During a fox hunt a line per second in /log/foxhunt.csv: time, "
          "frequency, level and, with a GPS fix, the position.",
          OFF_ON),
    [SETTING_BOOT_TIME] =
        H(D "Boot time",
          "How long the boot screen stays. The radio does not receive before "
          "it is gone.",
          "1 s|2 s|3 s|5 s"),
    [SETTING_QR_CONTENT] =
        H(MT "QR code",
          "What the page QR code shows for the camera of a phone. Map link "
          "opens openstreetmap.org at the position. Nothing is transmitted.",
          "Position|Map link|Callsign|DMR ID|Channel"),
    [SETTING_SPECTRUM_PEAKS] =
        H(MT "Audio peaks",
          "The page Audio spectrum also shows the highest level of the last "
          "moments of each frequency.",
          OFF_ON),
};

static const char *const sectionHelp[SECTION_COUNT] = {
    [SECTION_UI] = "Display, keys and voice prompts",
    [SECTION_RADIO] = "Identity, squelch, TX power and repeater shift",
    [SECTION_FM] = "FM: microphone, squelch tail",
    [SECTION_DMR] = "DMR",
    [SECTION_M17] = "M17",
    [SECTION_YSF] = "System Fusion",
    [SECTION_MODEM] = "Modem chip and deviation: change only to debug",
    [SECTION_SCAN] = "Channel and VFO scan",
    [SECTION_DUAL] = "Dual watch (A/B)",
    [SECTION_GPS] = "GPS and time zone",
    [SECTION_RTTY] = "RTTY",
    [SECTION_POCSAG] = "POCSAG pager",
    [SECTION_CW] = "CW beacon",
    [SECTION_APRS] = "APRS messages",
    [SECTION_OOK] = "OOK remotes (433 MHz sockets, gates)",
    [SECTION_SSTV] = "SSTV receive",
    [SECTION_SCOPE] = "Band scope",
    [SECTION_FOX] = "Fox hunt",
    [SECTION_LOG] = "Logs",
    [SECTION_STORAGE] = "USB and files",
    [SECTION_RECORDER] = "Voice recorder",
    [SECTION_NXDN] = "NXDN",
    [SECTION_DSTAR] = "D-STAR",
};

/*
 * Reads one text of settings_help_packed.h, a character at a time.
 */
struct helpReader {
    size_t code;               ///< Number of the next code in helpCodes[].
    uint16_t wait[HELP_DEPTH]; ///< Codes to unpack before it, last first.
    uint8_t waiting;
};

static unsigned int codeAt(const size_t number)
{
    const size_t bit = number * HELP_CODE_BITS;
    const uint8_t *p = &helpCodes[bit / 8];
    const uint32_t bits = p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16);

    return (bits >> (bit % 8)) & ((1U << HELP_CODE_BITS) - 1U);
}

/*
 * The next character, 0 after the last.
 */
static char nextChar(struct helpReader *r)
{
    unsigned int code;

    if (r->waiting > 0)
        code = r->wait[--r->waiting];
    else
        code = codeAt(r->code++);

    while (code >= HELP_FIRST_PAIR) {
        const size_t pair = (code - HELP_FIRST_PAIR) * 2;
        r->wait[r->waiting++] = (uint16_t)codeAt(pair + 1);
        code = codeAt(pair);
    }

    return (char)code;
}

/*
 * The next character of a part, 0 at its end.
 */
static char nextOfPart(struct helpReader *r)
{
    const char c = nextChar(r);
    return (c == HELP_PART_END) ? '\0' : c;
}

static void openPart(struct helpReader *r, const uint16_t id,
                     const enum settingHelpPart part)
{
    r->code = helpStarts[id];
    r->waiting = 0;
    for (unsigned int i = 0; i < (unsigned int)part; i++) {
        while (nextOfPart(r) != '\0')
            ;
    }
}

size_t settings_help(const uint16_t id, const enum settingHelpPart part,
                     char *buf, const size_t size)
{
    struct helpReader reader;
    size_t len = 0;

    openPart(&reader, id, part);
    for (char c = nextOfPart(&reader); c != '\0'; c = nextOfPart(&reader)) {
        if ((len + 1) < size)
            buf[len] = c;
        len++;
    }

    if (size > 0)
        buf[(len < size) ? len : (size - 1)] = '\0';
    return len;
}

void settings_helpLabel(const uint16_t id, char *buf, const size_t size)
{
    char where[HELP_LABEL_SIZE];

    if (settings_help(id, HELP_WHERE, where, sizeof(where)) == 0) {
        snprintf(buf, size, "%s", settings_info(id)->name);
        return;
    }

    const char *last = where;
    const char *next = strstr(last, HELP_PATH_SEPARATOR);
    while (next != NULL) {
        last = next + strlen(HELP_PATH_SEPARATOR);
        next = strstr(last, HELP_PATH_SEPARATOR);
    }
    snprintf(buf, size, "%s", last);
}

bool settings_helpChoice(const uint16_t id, int64_t index, char *buf,
                         const size_t size)
{
    struct helpReader reader;
    size_t len = 0;
    char c;

    buf[0] = '\0';
    openPart(&reader, id, HELP_CHOICES);
    c = nextOfPart(&reader);
    if (c == '\0')
        return false;

    for (; index > 0; index--) {
        while ((c != '\0') && (c != '|'))
            c = nextOfPart(&reader);
        if (c == '\0')
            return false;
        c = nextOfPart(&reader);
    }

    for (; (c != '\0') && (c != '|'); c = nextOfPart(&reader)) {
        if ((len + 1) < size)
            buf[len++] = c;
    }
    buf[len] = '\0';
    return true;
}

const char *settings_sectionHelp(const uint8_t section)
{
    return sectionHelp[section];
}

/*
 * Whether a part of a menu path, len characters, is the name, ignoring
 * the case of ASCII letters.
 */
static bool samePart(const char *part, const size_t len, const char *name)
{
    if (strlen(name) != len)
        return false;

    for (size_t i = 0; i < len; i++) {
        char a = part[i];
        char b = name[i];
        if ((a >= 'A') && (a <= 'Z'))
            a += 'a' - 'A';
        if ((b >= 'A') && (b <= 'Z'))
            b += 'a' - 'A';
        if (a != b)
            return false;
    }

    return true;
}

/*
 * Whether a menu path holds the menu and ends with the label.
 */
static bool pathMatches(const char *where, const char *menu, const char *label)
{
    const size_t sepLen = strlen(HELP_PATH_SEPARATOR);
    bool inMenu = (menu == NULL);
    const char *part = where;
    const char *sep = strstr(part, HELP_PATH_SEPARATOR);

    while (sep != NULL) {
        if ((menu != NULL) && samePart(part, (size_t)(sep - part), menu))
            inMenu = true;
        part = sep + sepLen;
        sep = strstr(part, HELP_PATH_SEPARATOR);
    }

    return inMenu && samePart(part, strlen(part), label);
}

int settings_helpFind(const char *menu, const char *label)
{
    char where[HELP_LABEL_SIZE];

    for (uint16_t id = 0; id < SETTING_COUNT; id++) {
        if ((settings_help(id, HELP_WHERE, where, sizeof(where)) > 0)
            && pathMatches(where, menu, label))
            return id;
    }

    return -ENOENT;
}
