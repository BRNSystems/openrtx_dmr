/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_DEST_H
#define M17_DEST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * M17 destination book: a list of reflectors with their module and a list
 * of stations, kept on the flash file system as M17_DEST_FILE, one entry a
 * line ("R <name> <module>", "S <callsign>"), see docs/specs/m17-extras.md.
 * The book lives on the heap of whoever uses it, loaded and saved whole.
 */

#define M17_DEST_DIR "/m17"           ///< Directory of the book.
#define M17_DEST_FILE "/m17/dest.txt" ///< The book.
#define M17_DEST_MAX 32               ///< Entries in each list.
#define M17_DEST_CALL_SIZE 10         ///< Callsign or name, with NUL.
#define M17_DEST_NAME_MAX 8           ///< Characters of a reflector.
#define M17_DEST_LINE_MAX 13          ///< "R " name ' ' module '\n'.
#define M17_DEST_FILE_MAX (2 * M17_DEST_MAX * M17_DEST_LINE_MAX)

/**
 * The two lists.
 */
enum m17DestList {
    M17_DEST_REFLECTORS = 0, ///< Reflectors, each with a module.
    M17_DEST_STATIONS,       ///< Stations.
    M17_DEST_LISTS,          ///< Number of lists.
};

/**
 * Reflector commands, sent in the destination field.
 */
enum m17DestCommand {
    M17_CMD_LINK = 0, ///< Link to the reflector and module of an entry.
    M17_CMD_UNLINK,   ///< "UNLINK".
    M17_CMD_INFO,     ///< "INFO".
    M17_CMD_ECHO,     ///< "ECHO".
    M17_CMD_COUNT,    ///< Number of commands.
};

/**
 * One entry.
 */
struct m17Dest {
    char call[M17_DEST_CALL_SIZE]; ///< Callsign or reflector name.
    char module;                   ///< Reflector module 'A'-'Z', 0: station.
};

/**
 * Both lists.
 */
struct m17DestBook {
    struct m17Dest entry[M17_DEST_LISTS][M17_DEST_MAX]; ///< Entries.
    uint8_t count[M17_DEST_LISTS];                      ///< Used entries.
};

/**
 * Empty both lists.
 *
 * @param book: the book.
 */
void m17dest_clear(struct m17DestBook *book);

/**
 * Add an entry at the end of a list. The callsign is stored upper case.
 *
 * @param book: the book.
 * @param list: enum m17DestList.
 * @param call: callsign, or reflector name (at most M17_DEST_NAME_MAX).
 * @param module: reflector module 'A'-'Z' (lower case accepted); ignored
 * for a station.
 * @return 0, -EINVAL for a bad callsign, name, module or list, -EEXIST if
 * the entry is there already, -ENOSPC if the list is full.
 */
int m17dest_add(struct m17DestBook *book, const uint8_t list, const char *call,
                const char module);

/**
 * Remove an entry, the following ones move up.
 *
 * @param book: the book.
 * @param list: enum m17DestList.
 * @param index: entry to remove.
 * @return 0, -EINVAL for a bad list, -ENOENT for a bad index.
 */
int m17dest_remove(struct m17DestBook *book, const uint8_t list,
                   const size_t index);

/**
 * Find an entry.
 *
 * @param book: the book.
 * @param list: enum m17DestList.
 * @param call: callsign or name, any case.
 * @param module: reflector module, ignored for a station.
 * @return its index, or -ENOENT.
 */
int m17dest_find(const struct m17DestBook *book, const uint8_t list,
                 const char *call, const char module);

/**
 * The destination field text of an entry: the callsign of a station, the
 * name of a reflector padded with spaces to eight characters followed by
 * the module letter.
 *
 * @param dest: the entry.
 * @param text: destination, M17_DEST_CALL_SIZE bytes.
 */
void m17dest_text(const struct m17Dest *dest, char *text);

/**
 * The destination field text of a command.
 *
 * @param command: enum m17DestCommand.
 * @param reflector: entry of M17_CMD_LINK, ignored by the others.
 * @param text: destination, M17_DEST_CALL_SIZE bytes.
 * @return 0, -EINVAL for an unknown command or a link without a reflector.
 */
int m17dest_commandText(const uint8_t command, const struct m17Dest *reflector,
                        char *text);

/**
 * Read a book from the text of the file. Lines that are not valid entries
 * are skipped, as are entries past a full list.
 *
 * @param book: filled, emptied first.
 * @param text: file contents, need not be terminated.
 * @param len: bytes in text.
 */
void m17dest_parse(struct m17DestBook *book, const char *text,
                   const size_t len);

/**
 * Write a book as the text of the file.
 *
 * @param book: the book.
 * @param text: destination, M17_DEST_FILE_MAX bytes are always enough.
 * @param size: bytes of text.
 * @return bytes written, without a terminator.
 */
size_t m17dest_format(const struct m17DestBook *book, char *text,
                      const size_t size);

/**
 * Load the book from M17_DEST_FILE. A missing file is an empty book.
 *
 * @param book: filled.
 * @return 0, or the negative errno value of the file system (-ENODEV
 * without a mounted volume, the book then empty), -ENOMEM.
 */
int m17dest_load(struct m17DestBook *book);

/**
 * Save the book to M17_DEST_FILE, creating M17_DEST_DIR if needed.
 *
 * @param book: the book.
 * @return 0, or the negative errno value of the file system, -ENOMEM.
 */
int m17dest_save(const struct m17DestBook *book);

#ifdef __cplusplus
}
#endif

#endif // M17_DEST_H
