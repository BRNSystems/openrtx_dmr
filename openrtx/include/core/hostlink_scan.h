/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HOSTLINK_SCAN_H
#define HOSTLINK_SCAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Operations of HOSTLINK_CMD_SCAN (core/hostlink.h), the first payload
 * byte. Payloads, then response payloads after the status; little endian.
 */
enum hostlinkScanOp {
    /// -, then state (1, enum scanReportState), flags (1, enum
    /// scanReportFlag), position (4), channel (2, 0xFFFF on a VFO scan),
    /// RX frequency (4), deleted (1), skipped channels marked (1).
    HOSTLINK_SCAN_STATUS = 0x00,
    /// List (1: 0 channels, 1 VFO), for the VFO optionally lower and upper
    /// edge (4 + 4, Hz, both 0: the band of the VFO): start a scan as '*'
    /// does. -EPERM off the main screen of that list, -EBUSY while
    /// transmitting or scanning, -ERANGE for edges out of band.
    HOSTLINK_SCAN_START = 0x01,
    /// -: end the scan as ESC does. -EPERM if no scan runs.
    HOSTLINK_SCAN_STOP = 0x02,
    /// -: delete the tuned channel for this scan, as '*'. -EPERM if no scan
    /// runs.
    HOSTLINK_SCAN_DELETE = 0x03,
    /// Channel (2), then skip (1: 0 or 1).
    HOSTLINK_SCAN_SKIP_GET = 0x04,
    /// Channel (2), skip (1): mark or unmark. -ENOSPC when full.
    HOSTLINK_SCAN_SKIP_SET = 0x05,
    /// -: unmark every channel.
    HOSTLINK_SCAN_SKIP_CLEAR = 0x06,
    /// -, then resume (1, enum scanResume), PTT (1, enum scanPtt), hang
    /// (2, ms), dwell (2, ms), lower edge (4), upper edge (4), guard (2,
    /// ms), listen times (5 x 2, ms, enum scanListenKind order), priority
    /// looks on a stop (1).
    HOSTLINK_SCAN_SETTINGS_GET = 0x07,
    /// As the response of HOSTLINK_SCAN_SETTINGS_GET. -ERANGE for a value
    /// out of range: hang and dwell are multiples of 100 ms, guard (20 -
    /// 300) and listen (20 - 1000) of 10 ms, an edge 0 or in band.
    HOSTLINK_SCAN_SETTINGS_SET = 0x08,
    /// -, then channel (2, 0xFFFF: none), interval (1, s).
    HOSTLINK_SCAN_PRIORITY_GET = 0x09,
    /// Channel (2, 0xFFFF: none), interval (1, 1 - 30 s). -ERANGE out of
    /// range.
    HOSTLINK_SCAN_PRIORITY_SET = 0x0A,
};

#define HOSTLINK_SCAN_STATUS_BYTES 14 ///< Of HOSTLINK_SCAN_STATUS, the event.

/**
 * Run a HOSTLINK_CMD_SCAN command. Called from the host link thread.
 *
 * @param arg: command payload, the operation first.
 * @param len: bytes in arg.
 * @param resp: response payload, after the status byte.
 * @param respLen: set to the bytes in resp.
 * @return 0 on success, a negative errno value otherwise.
 */
int hostlink_scanCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                         size_t *respLen);

/**
 * Fill a HOSTLINK_EVT_SCAN payload when the scan stopped, resumed or ended
 * since the last call. Called from the host link thread.
 *
 * @param payload: HOSTLINK_SCAN_STATUS_BYTES bytes.
 * @return true if there is an event to send.
 */
bool hostlink_scanEvent(uint8_t *payload);

#ifdef __cplusplus
}
#endif

#endif // HOSTLINK_SCAN_H
