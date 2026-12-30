/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OOK_PRESETS_H
#define OOK_PRESETS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/datatypes.h"
#include "core/settings.h"
#include "core/text_file.h"
#include "protocols/data/ook.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * OOK remote presets in a CSV file on the flash file system, one preset
 * per line, so that they can be edited on a computer:
 *
 *     name,protocol,code,argument,extra,pulse_us,repeats,freq_hz
 *     Gate,EV1527,0x12345,3,0,350,5,433920000
 *     Shed,PT2262,0F0F11FF0F01,,,300,8
 *
 * The protocol is its name (PT2262, EV1527, rc-switch, Intertechno,
 * Manchester, any case) or its number. The code is decimal or 0x hex; for
 * PT2262 it is the trits (0, 1, F or 2) and the trit count comes from it.
 * Empty argument and extra are 0. The frequency can be left out, empty or 0:
 * the preset is then sent on the channel's. A line starting with # and the header
 * line are skipped; a line that does not make a valid preset is skipped
 * and logged with its number.
 */

#define OOK_PRESETS_DIR "/ook"              ///< Directory of the file.
#define OOK_PRESETS_FILE "/ook/presets.csv" ///< The presets.
#define OOK_PRESETS_MAX 64U                 ///< Presets read, at most.
#define OOK_PRESETS_LINE_SIZE 112U          ///< Longest line, with NUL.

/**
 * A line of the file. The remote alone is what settings_t holds: its layout
 * is fixed.
 */
struct ookPreset {
    struct ook_remote_profile remote; ///< What is sent.
    freq_t frequency;                 ///< Hz, 0 for the channel's.
};

/**
 * Presets read from the file, on the heap.
 */
struct ookPresets {
    struct ookPreset *preset; ///< count presets, NULL for none.
    size_t count;             ///< Number of presets.
    uint16_t skipped;         ///< Lines of the file refused.
};

/**
 * @param protocol: an enum ook_protocol value.
 * @return its name, "Invalid" for a value out of range.
 */
const char *ookPresets_protocolName(const uint8_t protocol);

/**
 * Check a preset's frequency.
 *
 * @param frequency: Hz.
 * @return true for 0, the channel's, and in the bands of the radio.
 */
bool ookPresets_frequencyValid(const freq_t frequency);

/**
 * Check that a preset can be sent: valid for its protocol, repeats within
 * OOK_MAX_REPEATS, a name and a valid frequency.
 *
 * @param preset: the preset.
 * @return true if it can be sent.
 */
bool ookPresets_valid(const struct ookPreset *preset);

/**
 * Parse one line of the file.
 *
 * @param line: NUL terminated line, changed in place.
 * @param preset: filled with the preset, configured set.
 * @return 0 for a preset, 1 for a comment, an empty or the header line,
 * -EINVAL for a line that is not a valid preset.
 */
int ookPresets_parseLine(char *line, struct ookPreset *preset);

/**
 * Write a preset as a line of the file, without the newline.
 *
 * @param preset: the preset.
 * @param line: output buffer.
 * @param size: its bytes, OOK_PRESETS_LINE_SIZE is enough.
 * @return 0, -ENOSPC if the line was cut.
 */
int ookPresets_formatLine(const struct ookPreset *preset, char *line,
                          const size_t size);

/**
 * Read the file, replacing what list held.
 *
 * @param list: the presets; empty on an error.
 * @param report: lines taken and skipped, may be NULL.
 * @return 0, -ENOENT without the file, -ENOMEM, or the file system's error.
 */
int ookPresets_load(struct ookPresets *list, struct textReport *report);

/**
 * Write the file whole, the header line first.
 *
 * @param list: the presets.
 * @return 0, or the file system's error (the old file then stays).
 */
int ookPresets_save(struct ookPresets *list);

/**
 * Release the presets of a list, which is left empty.
 *
 * @param list: the presets.
 */
void ookPresets_free(struct ookPresets *list);

/**
 * Append a preset to a list.
 *
 * @param list: the presets.
 * @param preset: copied at the end.
 * @return 0, -ENOSPC past OOK_PRESETS_MAX, -ENOMEM.
 */
int ookPresets_append(struct ookPresets *list, const struct ookPreset *preset);

/**
 * Remove a preset from a list.
 *
 * @param list: the presets.
 * @param index: below list->count.
 */
void ookPresets_remove(struct ookPresets *list, const size_t index);

/**
 * Create the file from the profiles settings_t held before the presets
 * moved to it, once: the configured profiles are written and then marked
 * unconfigured, so that removing the file later gives an empty one.
 * Nothing is done when the file is there.
 *
 * @param settings: the settings, the old profiles changed.
 * @return 0 when the file was written, 1 when it was there, or the file
 * system's error.
 */
int ookPresets_migrate(settings_t *settings);

/**
 * Make a preset the one PTT sends in OOK mode.
 *
 * @param preset: copied; NULL for none.
 */
void ookPresets_setActive(const struct ookPreset *preset);

/**
 * Get the preset PTT sends, from any thread.
 *
 * @param preset: filled with a copy.
 * @return true if there is one.
 */
bool ookPresets_getActive(struct ookPreset *preset);

/**
 * Load the file and make the preset at an index the active one, or none
 * if the index is past the end.
 *
 * @param index: preset index, ook_selected_profile.
 * @return 0, or the error of ookPresets_load().
 */
int ookPresets_activate(const size_t index);

#ifdef __cplusplus
}
#endif

#endif // OOK_PRESETS_H
