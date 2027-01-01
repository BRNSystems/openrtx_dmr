/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTTP_ROWS_H
#define HTTP_ROWS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/http.h"
#include "core/http_pages.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The rows of the pages of core/http_pages.h that have a source of their
 * own, as httpRoute.row, and what the rows of several pages share. All on
 * the host link thread.
 */

/**
 * Add a frequency in MHz.
 *
 * @param t: the page.
 * @param hz: the frequency.
 */
void httpRow_frequency(struct httpText *t, const uint32_t hz);

/**
 * Add millionths, as of degrees.
 *
 * @param t: the page.
 * @param value: the number.
 */
void httpRow_micro(struct httpText *t, const int32_t value);

/**
 * Add a text of a field that may lack its NUL.
 *
 * @param t: the page.
 * @param text: the text.
 * @param size: size of the field.
 */
void httpRow_field(struct httpText *t, const char *text, const size_t size);

/**
 * Add a date and time.
 *
 * @param t: the page.
 * @param minutes: as sms_history_minutes(), 0: "-".
 */
void httpRow_minutes(struct httpText *t, const uint32_t minutes);

/**
 * Add how long ago something was.
 *
 * @param t: the page.
 * @param ms: the time since.
 */
void httpRow_age(struct httpText *t, const uint32_t ms);

/**
 * Start a form for the page, with the token.
 *
 * @param page: the page.
 * @param t: the page.
 */
void httpRow_form(const struct httpPage *page, struct httpText *t);

/**
 * Read a value of the query.
 *
 * @param page: the page.
 * @param name: its name.
 * @param out: the value, "" without one.
 * @param size: size of out.
 * @return as http_formValue().
 */
int httpRow_query(const struct httpPage *page, const char *name, char *out,
                  const size_t size);

/**
 * Whether the position may be shown to who asks.
 *
 * @param page: the page.
 * @return true if it may.
 */
bool httpRow_showsPosition(const struct httpPage *page);

/*
 * Chat, message board: core/http_guests.c
 */

bool httpGuests_chatRow(struct httpPage *page, const uint32_t index,
                        struct httpText *t);
bool httpGuests_linesRow(struct httpPage *page, const uint32_t index,
                         struct httpText *t);
bool httpGuests_boardRow(struct httpPage *page, const uint32_t index,
                         struct httpText *t);

/**
 * Take a line for the room.
 *
 * @return as httpPages_post().
 */
int httpGuests_postLine(const struct httpPage *page, const char *form,
                        const size_t len);

/**
 * Take a note for the board, or delete one.
 *
 * @return as httpPages_post().
 */
int httpGuests_postNote(const struct httpPage *page, const char *form,
                        const size_t len);

/*
 * Text editor: core/http_edit.c
 */

#define HTTP_EDIT_TEXT 8000 ///< Longest file it edits, bytes.

/**
 * @param page: the page.
 * @return true if who asks may edit files now.
 */
bool httpEdit_allowed(const struct httpPage *page);

bool httpEdit_row(struct httpPage *page, const uint32_t index,
                  struct httpText *t);

/**
 * Write a file, if it is still as it was when the page was made.
 *
 * @return as httpPages_post(), -EEXIST for a file changed meanwhile.
 */
int httpEdit_post(const struct httpPage *page, const char *form,
                  const size_t len);

/*
 * What was received: core/http_heard.c
 */

bool httpHeard_aprsRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t);
bool httpHeard_pagerRow(struct httpPage *page, const uint32_t index,
                        struct httpText *t);
bool httpHeard_sensorRow(struct httpPage *page, const uint32_t index,
                         struct httpText *t);
bool httpHeard_sondeRow(struct httpPage *page, const uint32_t index,
                        struct httpText *t);
bool httpHeard_warningRow(struct httpPage *page, const uint32_t index,
                          struct httpText *t);

/*
 * Signal strength and band scope: core/http_signal.c
 */

bool httpSignal_row(struct httpPage *page, const uint32_t index,
                    struct httpText *t);

/**
 * Keep the signal strength while the page is allowed.
 *
 * @param now: tick, ms.
 */
void httpSignal_run(const uint32_t now);

/**
 * Forget it.
 */
void httpSignal_close(void);

/*
 * Next passes of the satellites: core/http_satellites.c
 */

bool httpSatellites_row(struct httpPage *page, const uint32_t index,
                        struct httpText *t);

/**
 * Go on looking for passes, for some ms at most.
 *
 * @param now: tick, ms.
 */
void httpSatellites_run(const uint32_t now);

/**
 * Forget the passes.
 */
void httpSatellites_close(void);

/*
 * Games, the radio itself, number of visits: core/http_about.c
 */

bool httpAbout_gameRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t);
bool httpAbout_row(struct httpPage *page, const uint32_t index,
                   struct httpText *t);

/**
 * Write the number of visits now and then.
 *
 * @param now: tick, ms.
 */
void httpAbout_run(const uint32_t now);

/**
 * Write the number of visits, if it changed.
 */
void httpAbout_close(void);

#ifdef __cplusplus
}
#endif

#endif // HTTP_ROWS_H
