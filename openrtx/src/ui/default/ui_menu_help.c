/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/utils.h"
#include "ui/ui_default.h"
#include <strings.h>

/*
 * Help of the menu entries that are no settings; those are in
 * core/settings_help.c.
 */
struct entryHelp {
    uint8_t screen;
    const char *label; ///< As the menu shows it, NULL: every entry.
    const char *text;
};

static const struct entryHelp entries[] = {
    { MENU_TOP, "Banks", "Choose the zone in use." },
    { MENU_TOP, "Channels", "Enter tunes to a channel." },
    { MENU_TOP, "Contacts", "Enter calls one from now on." },
    { MENU_TOP, "Messages", "Texts and SSTV pictures." },
    { MENU_TOP, "GPS",
      "1 stores the place, 2 the stored ones, 3 trip, 4 repeaters." },
    { MENU_TOP, "Scope", "Signals around the frequency. Receives only." },
    { MENU_TOP, "Fox hunt", "Signal strength as a bar and a tone." },
    { MENU_TOP, "Last heard",
      "Who was received last. Enter shows what to do." },
    { MENU_TOP, "APRS", "The stations heard. Settings: Settings, APRS." },
    { MENU_TOP, "Recorder", "Record and play what is heard, or your voice." },
    { MENU_TOP, "Files", "Look at, copy, delete and send files on the radio." },
    { MENU_TOP, "USB Files", "The files of the radio on a PC." },
    { MENU_TOP, "USB Network",
      "The radio as a network card of the PC, with web pages." },
    { MENU_TOP, "Tools",
      "Calculator, network, scripts, satellites and others." },
    { MENU_TOP, "Games", "Eight games, some of them against another radio." },
    { MENU_TOP, "Settings", "All settings. Hold # on one for its help." },
    { MENU_TOP, "Info", "Version, battery, memory and hardware." },
    { MENU_TOP, "About", "Who made this firmware." },
    { MENU_TOP, "Help", "What the keys do." },

    { MENU_SETTINGS, "Display", "Light, home screen, colours." },
    { MENU_SETTINGS, "Time & Date",
      "Set the clock. Enter starts, Enter ends." },
    { MENU_SETTINGS, "GPS", "GPS on, power saving, clock, tracks." },
    { MENU_SETTINGS, "Radio",
      "Steps, shift, transmitting, scan, dual watch, logs." },
    { MENU_SETTINGS, "FM", "Tones, squelch, roger beep, VOX." },
    { MENU_SETTINGS, "Selcall", "5-tone, MDC1200, DTMF, weather warnings." },
    { MENU_SETTINGS, "DMR", "Your DMR ID, the filters and texts of DMR." },
    { MENU_SETTINGS, "DMR Extras",
      "Private calls, emergency, roaming, voice level." },
    { MENU_SETTINGS, "M17", "Your callsign, access number, destinations." },
    { MENU_SETTINGS, "System Fusion", "The settings of the Yaesu voice mode." },
    { MENU_SETTINGS, "All modes",
      "Receive whatever mode is on the channel." },
    { MENU_SETTINGS, "RTTY", "The settings of radio teletype." },
    { MENU_SETTINGS, "POCSAG", "The settings of pagers, and pages received." },
    { MENU_SETTINGS, "CW", "Speed and keying of Morse code." },
    { MENU_SETTINGS, "SSTV Source", "What the mode SSTV sends." },
    { MENU_SETTINGS, "OOK Remotes", "Codes of remote controls." },
    { MENU_SETTINGS, "Scope & Fox", "The settings of Scope and Fox hunt." },
    { MENU_SETTINGS, "Recorder",
      "Record by itself, quality, and what a recording holds." },
    { MENU_SETTINGS, "APRS", "Symbol, path, digipeater, beacons." },
    { MENU_SETTINGS, "Security", "PIN, key lock, standby." },
    { MENU_SETTINGS, "Accessibility", "Voice prompts, beeps, long press." },
    { MENU_SETTINGS, "Save Settings",
      "Write them now, not only when switched off." },
    { MENU_SETTINGS, "Default Settings",
      "As delivered, after a question. Channels stay." },
    { MENU_SETTINGS, "Bootloader",
      "Wait for new firmware from the PC. Switch off and on to come back." },

    { SETTINGS_RADIO, "TX & shift", "Offset, power, transmit timer." },
    { SETTINGS_RADIO, "Scan", "Its limits and the priority channel." },
    { SETTINGS_RADIO, "Dual watch", "Listen to two frequencies in turns." },
    { SETTINGS_RADIO, "Logging", "The event log and the log file." },
    { SETTINGS_RADIO, "USB & screen",
      "Files over USB, pictures of the screen." },
    { SETTINGS_RADIO, "File transfer", "Receiving files by radio." },
    { SETTINGS_RADIO, "Modem & debug",
      "Leave these as they are unless you measure." },

    { SETTINGS_RADIO, "Offset",
      "From the receive to the transmit frequency, for repeaters." },
    { SETTINGS_RADIO, "Direction",
      "Whether the offset goes up (+) or down (-)." },
    { SETTINGS_RADIO, "Step",
      "How far a turn or a key changes the "
      "frequency." },
    { SETTINGS_RADIO, "USB Files", "The files of the radio on a PC." },
    { SETTINGS_FM, "CTCSS Tone", "Sent to open a repeater, or waited for." },
    { SETTINGS_FM, "CTCSS En.",
      "Whether the tone is sent, waited for, or both." },
    { SETTINGS_FM, "Tone search", "Find the tone of the signal received." },
    { SETTINGS_FM, "Auto sql",
      "Set the squelch just above the noise. Do it on a free frequency." },
#ifdef CONFIG_POCSAG
    { SETTINGS_POCSAG, "Received", "The pages received." },
#endif

#ifdef CONFIG_OOK
    { SETTINGS_OOK, NULL,
      "Enter opens a code. Below the stored ones are those heard." },
    { SETTINGS_OOK_PROFILE, "Name", "What the lists call it." },
    { SETTINGS_OOK_PROFILE, "Protocol",
      "The kind of remote control: how a bit is sent." },
    { SETTINGS_OOK_PROFILE, "Code", "The number the remote control sends." },
    { SETTINGS_OOK_PROFILE, "Argument",
      "The button or channel, for the protocols that have one." },
    { SETTINGS_OOK_PROFILE, "Extra",
      "A second value, for the protocols that have one." },
    { SETTINGS_OOK_PROFILE, "Pulse us",
      "Length of the short pulse in microseconds; 0: as usual." },
    { SETTINGS_OOK_PROFILE, "Repeats", "How often the code is sent in a row." },
    { SETTINGS_OOK_PROFILE, "TX freq", "Frequency it is sent on." },
    { SETTINGS_OOK_PROFILE, "Save Profile", "Keep the changes." },
    { SETTINGS_OOK_PROFILE, "Delete", "Remove this stored code." },
#endif
    { MENU_BACKUP_RESTORE, "Backup", "Send the flash memory to a PC." },
    { MENU_BACKUP_RESTORE, "Restore", "Overwrite the flash memory from a PC." },
    { MENU_INFO, NULL, "The state of the radio. Nothing changes here." },

#ifdef CONFIG_USB_NET
    { SETTINGS_USB_NET, "PC", "The address of the PC." },
    { SETTINGS_USB_NET, "Web pages", "Which pages the web site shows." },
    { SETTINGS_USB_NET, "By radio", "What others may open through the air." },
    { SETTINGS_USB_NET, "All addresses", "The addresses of the radio." },
#endif
#ifdef CONFIG_APRS
    { SETTINGS_APRS, "Beacons", "Send your position by itself." },
#ifdef CONFIG_APRS_AUTO
    { SETTINGS_APRS_BEACON, "Status",
      "When the next position is sent, or why none is." },
#endif
#endif
#ifdef CONFIG_M17
    { SETTINGS_M17, "Destinations", "Enter uses one, # held deletes it." },
    { SETTINGS_M17, "BERT",
      "Test pattern to count errors. Sending TRANSMITS." },
#endif
#ifdef CONFIG_SMS_HISTORY
    { SMS_MENU, "New Message", "Write a text and send it." },
    { SMS_MENU, "Inbox", "Texts received and sent." },
    { SMS_MENU, "Notice", "A box for each message received." },
    { SMS_MENU, "Sound", "A tone for each message received." },
    { SMS_TRANSPORT, "More modes", "Other DMR formats, RTTY, CW and tones." },
    { SMS_MENU, "Contacts", "The people you write to." },
    { SMS_MENU, "Send Picture",
      "From the folders sstv or screens. Enter twice TRANSMITS." },
    { SMS_MENU, "Clear Inbox", "Delete all texts, after a question." },
    { SMS_MENU, "SSTV Pictures", "Look at the pictures received." },
    { SMS_MENU, "SSTV", "Pictures, and the settings of SSTV." },
    { SMS_MENU, "Settings", "The settings of the messages." },
    { SMS_COMPOSE, "Recipient",
      "Who gets it: a contact, an ID or a "
      "callsign." },
    { SMS_COMPOSE, "Message", "Type the text." },
    { SMS_COMPOSE, "Quick Text", "Take a text written before." },
    { SMS_COMPOSE, "Send Now", "TRANSMIT it, in the mode of the recipient." },
#endif

#ifdef CONFIG_TOOLS
    { TOOLS, "Calculator",
      "Type a calculation. * has the signs, # the "
      "functions." },
    { TOOLS, "Ciphers", "Toys, not security." },
    { TOOLS, "RF calculations", "Antennas, cables, SWR and others." },
    { TOOLS, "Unit conversion", "Lengths, powers and others." },
    { TOOLS, "Diagnostics", "Memory, threads, last crash." },
    { TOOLS, "Ping", "Ask another radio by data. TRANSMITS." },
    { TOOLS, "Packets heard", "The data packets on the channel." },
    { TOOLS, "Status by radio",
      "Ask another radio for its battery and position. TRANSMITS." },
    { TOOLS, "All addresses", "The network addresses of the radio." },
    { TOOLS, "Web pages", "Small web pages, from USB, by radio or files." },
    { TOOLS, "Terminal", "A text connection to a computer." },
    { TOOLS, "IRC", "Chat through a server on the network." },
    { TOOLS, "More tools", "Satellites, relay, lone worker and others." },
    { TOOLS, "Scripts", "Start and stop the little programs on the radio." },
    { TOOLS, "DMR call", "Type an ID or talkgroup, then use the PTT." },
#endif
#ifdef CONFIG_FIELD_TOOLS
    { TOOLS, "Missed calls", "Private calls that nobody answered." },
    { TOOLS, "Satellites", "Next passes and frequencies." },
    { TOOLS, "Radar", "The APRS stations around you." },
    { TOOLS, "Map", "A map from a file, with you, the stations and waypoints." },
    { TOOLS, "Locator, sun", "Locator, distances, sunrise and sunset." },
    { TOOLS, "Fixed position", "Your place when the GPS has none." },
    { TOOLS, "Converter", "Shift the frequency shown." },
    { TOOLS, "Morse trainer", "Learn to read Morse." },
    { TOOLS, "One-time codes", "Codes for logging in." },
    { TOOLS, "Relay", "Send again what is received. TRANSMITS by itself." },
    { TOOLS, "Lone worker", "An alarm when no key is pressed for long." },
    { TOOLS, "PACE plan", "Four ways to get in touch." },
    { TOOLS, "Schedules", "Alarms, and tuning to a net." },
    { TOOLS, "Net control", "The list of the stations in a net." },
    { TOOLS, "Over reports", "Length and level of the last overs heard." },
    { TOOLS, "Profiles", "Settings kept under a name, to switch to." },
    { TOOLS, "Shortcuts", "What the digits open when held." },
    { TOOLS, "Zone places", "The place on the map where a zone is used." },
    { TOOLS, "Battery", "Voltage, time left and the last 24 hours." },
    { TOOLS, "QR code", "Position, callsign or channel for a phone." },
    { TOOLS, "Audio spectrum", "The tones in the FM audio received." },
    { TOOLS, "Audio scope", "The FM audio received as a wave." },
    { TOOLS, "Tone counter", "Counts the frequency of one tone in FM audio." },
    { TOOLS, "Settings", "The settings of these tools." },
#endif

#ifdef CONFIG_GAMES
    { GAMES, "Join a radio game", "Wait for another radio." },
    { GAMES, "Breakout", "4 and 6 move." },
    { GAMES, "Pong", "Tennis." },
    { GAMES, "Blocks", "5 turns, 0 drops." },
    { GAMES, "Snake", "Eat, do not bite yourself. 2, 4, 6, 8." },
    { GAMES, "2048", "Push equal numbers together. 2, 4, 6, 8." },
    { GAMES, "Mines", "5 opens, * marks." },
    { GAMES, "Chess", "Against the radio or another one." },
    { GAMES, "Four in a row", "Four of yours in a line win." },
#endif
};

const char *_ui_menuHelpText(const uint8_t screen, const char *label)
{
    for (size_t i = 0; i < ARRAY_SIZE(entries); i++) {
        if ((entries[i].screen == screen)
            && ((entries[i].label == NULL)
                || (strcasecmp(entries[i].label, label) == 0)))
            return entries[i].text;
    }

    return NULL;
}
