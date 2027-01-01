/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_VOICE_RECORDER

#ifndef CONFIG_SETTINGS_FILE
#error The Recorder settings screen needs CONFIG_SETTINGS_FILE
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/file_browser.h"
#include "core/fs.h"
#include "core/graphics.h"
#include "core/rec_capture.h"
#include "core/rec_file.h"
#include "core/recorder.h"
#include "core/settings_table.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

/*
 * The Recorder screen, docs/specs/voice-recorder.md: the state of the
 * recorder, the recordings of REC_DIR to pick from, and the keys to record,
 * pause, play and send.
 */

#define LIST_MAX 64          ///< Recordings listed, the newest kept.
#define FRAMES_PER_SECOND 50 ///< REC_FRAME_MS frames in a second.
#define SECONDS_PER_MINUTE 60
#define LEVEL_BAR_H 4        ///< Height of the level bar, pixels.
#define LEVEL_BITS 15        ///< Bits of a full scale sample, 6 dB each.

/**
 * Parts of the screen.
 */
enum recView {
    REC_VIEW_MAIN = 0, ///< Status and the selected recording.
    REC_VIEW_SEND,     ///< Send the selected recording?
};

/**
 * What the screen keeps, on the heap while it is open.
 */
struct recScreen {
    char names[LIST_MAX][REC_NAME_SIZE]; ///< Recordings, sorted by name.
    char error[FBROWSER_ERROR_TEXT];     ///< Last error, shown.
    uint32_t freeBytes;                  ///< Free space of the volume.
    uint32_t generation;                 ///< fs_generation() listed.
    uint32_t changes;                    ///< recorder_changes() listed.
    uint8_t count;                       ///< Entries of names.
    uint8_t selected;                    ///< Entry selected.
    uint8_t source;                      ///< enum recorderSource.
    uint8_t view;                        ///< enum recView.
    bool hasError;                       ///< error is shown.
};

static struct recScreen *rs;

/*
 * Settings > Recorder, drawn by ui_settings_list.c. FM TX rec is left out
 * until own FM overs can be recorded (stage 2).
 */
const uint16_t ui_recorderSettings[] = {
    SETTING_REC_AUTO,
    SETTING_REC_FM,
    SETTING_REC_M17,
    SETTING_REC_DMR,
    SETTING_REC_YSF,
    SETTING_REC_MANUAL_DIR,
    SETTING_REC_FM_FORMAT,
    SETTING_REC_MEMO_FORMAT,
#ifdef CONFIG_FM_TX_MCU
    // Only where the radio can take FM audio from the MCU
    SETTING_REC_FM_TX,
#endif
    SETTING_REC_RX_STOPS_PLAY,
    SETTING_REC_COMMIT,
    SETTING_REC_HANG,
    SETTING_REC_MIN_FREE,
#if CONFIG_SPEAKER_RATE_MAX >= 16000
    SETTING_AUDIO_RATE,
#endif
    SETTING_REC_WAV_FORMAT,
};

const uint8_t ui_recorderSettingsNum = ARRAY_SIZE(ui_recorderSettings);

/*
 * Insert a name, shorter than REC_NAME_SIZE, in the sorted list. The names
 * start with the date, so the order is the order of recording; when the
 * list is full the oldest goes.
 */
static void insertName(const char *name)
{
    uint8_t pos = 0;

    while ((pos < rs->count) && (strcmp(rs->names[pos], name) < 0))
        pos++;

    if (rs->count == LIST_MAX) {
        if (pos == 0)
            return;
        memmove(rs->names[0], rs->names[1], (pos - 1) * REC_NAME_SIZE);
        pos--;
    } else {
        memmove(rs->names[pos + 1], rs->names[pos],
                (rs->count - pos) * REC_NAME_SIZE);
        rs->count++;
    }

    memcpy(rs->names[pos], name, strlen(name) + 1);
}

static void readFree(void)
{
    struct fsUsage usage;

    rs->freeBytes = 0;
    if ((fs_usage(&usage) == 0) && (usage.blocksUsed <= usage.blockCount))
        rs->freeBytes = (usage.blockCount - usage.blocksUsed) * usage.blockSize;
}

/*
 * List REC_DIR again, keeping the selection on the same name when it is
 * still there, else on the newest recording.
 */
static void loadList(void)
{
    char keep[REC_NAME_SIZE] = "";
    struct fsDir *dir;
    struct fsInfo info;

    if (rs->selected < rs->count)
        memcpy(keep, rs->names[rs->selected], REC_NAME_SIZE);

    rs->count = 0;
    rs->generation = fs_generation();
    rs->changes = recorder_changes();
    readFree();
    if (fs_dirOpen(&dir, REC_DIR) == 0) {
        while (fs_dirRead(dir, &info) > 0) {
            if ((info.type == FS_TYPE_FILE)
                && (strlen(info.name) < REC_NAME_SIZE)
                && recFile_isRecording(info.name))
                insertName(info.name);
        }
        fs_dirClose(dir);
    }

    rs->selected = (rs->count > 0) ? (rs->count - 1) : 0;
    for (uint8_t i = 0; i < rs->count; i++) {
        if (strcmp(rs->names[i], keep) == 0)
            rs->selected = i;
    }
}

void _ui_recorderErrorText(char *buf, const int err)
{
    switch (err) {
        case -EPERM:
            snprintf(buf, FBROWSER_ERROR_TEXT, "TX locked");
            break;
        case -EBUSY:
            snprintf(buf, FBROWSER_ERROR_TEXT, "Busy");
            break;
        case -EINVAL:
            snprintf(buf, FBROWSER_ERROR_TEXT, "Not a recording");
            break;
        case -ENOTSUP:
            snprintf(buf, FBROWSER_ERROR_TEXT, "Wrong mode");
            break;
        case -EPROTONOSUPPORT:
            snprintf(buf, FBROWSER_ERROR_TEXT, "Only 8/16 kHz");
            break;
        default:
            fbrowser_errorText(buf, err);
            break;
    }
}

static void showError(const int err)
{
    rs->hasError = err < 0;
    if (rs->hasError)
        _ui_recorderErrorText(rs->error, err);
}

/*
 * Path of the selected recording.
 */
static int selectedPath(char *path, const size_t size)
{
    if (rs->selected >= rs->count)
        return -ENOENT;

    snprintf(path, size, "%s/%s", REC_DIR, rs->names[rs->selected]);
    return 0;
}

static void toggleRecord(const struct recorderStatus *st)
{
    if ((st->flags & (RECORDER_FLAG_MANUAL | RECORDER_FLAG_MEMO)) != 0) {
        recorder_stop();
        showError(0);
        return;
    }

    showError(recorder_record(rs->source));
}

bool _ui_recorderPlaying(void)
{
    struct recorderStatus st;

    recorder_getStatus(&st);
    return (st.state == RECORDER_PLAYING) || (st.state == RECORDER_SENDING);
}

bool _ui_recorderStopPlaying(void)
{
    if (!_ui_recorderPlaying())
        return false;

    recorder_stop();
    return true;
}

static void togglePlay(void)
{
    char path[REC_PATH_SIZE];

    if (_ui_recorderStopPlaying()) {
        showError(0);
        return;
    }

    int ret = selectedPath(path, sizeof(path));
    if (ret == 0)
        ret = recorder_play(path);
    showError(ret);
}

static void send(void)
{
    char path[REC_PATH_SIZE];

    int ret = selectedPath(path, sizeof(path));
    if (ret == 0)
        ret = recorder_send(path);
    showError(ret);
}

int _ui_recorderEnter(void)
{
    free(rs);
    rs = calloc(1, sizeof(struct recScreen));
    if (rs == NULL)
        return -ENOMEM;

    loadList();
    return 0;
}

void _ui_recorderExit(void)
{
    free(rs);
    rs = NULL;
}

bool _ui_recorderOpen(void)
{
    return rs != NULL;
}

static void selectStep(const int8_t dir)
{
    if (rs->count == 0)
        return;

    rs->selected = (rs->selected + rs->count + dir) % rs->count;
}

static void mainKey(const kbd_msg_t msg)
{
    struct recorderStatus st;

    recorder_getStatus(&st);
    if (msg.keys & KEY_ENTER) {
        toggleRecord(&st);
    } else if (msg.keys & KEY_STAR) {
        showError(recorder_pause());
    } else if (msg.keys & KEY_HASH) {
        togglePlay();
    } else if (msg.keys & KEY_0) {
        rs->source = (rs->source == RECORDER_SOURCE_MIC) ?
                         RECORDER_SOURCE_RADIO :
                         RECORDER_SOURCE_MIC;
    } else if (msg.keys & KEY_5) {
        if (rs->count > 0)
            rs->view = REC_VIEW_SEND;
    } else if (msg.keys & (KEY_UP | KNOB_LEFT)) {
        selectStep(-1);
    } else if (msg.keys & (KEY_DOWN | KNOB_RIGHT)) {
        selectStep(1);
    }
}

bool _ui_recorderKey(const kbd_msg_t msg)
{
    if (msg.keys == 0)
        return true;

    if (rs->view == REC_VIEW_SEND) {
        if (msg.keys & KEY_ENTER)
            send();
        if (msg.keys & (KEY_ENTER | KEY_ESC))
            rs->view = REC_VIEW_MAIN;
        return true;
    }

    if (msg.keys & KEY_ESC)
        return false;

    mainKey(msg);
    return true;
}

static const char *stateName(const struct recorderStatus *st)
{
    if ((st->flags & RECORDER_FLAG_PAUSED) != 0)
        return "Paused";

    switch (st->state) {
        case RECORDER_RECORDING:
            if ((st->flags & RECORDER_FLAG_MEMO) != 0)
                return "Rec mic";
            if ((st->flags & RECORDER_FLAG_MANUAL) != 0)
                return "Recording";
            return "Auto rec";
        case RECORDER_PLAYING:
            return "Playing";
        case RECORDER_SENDING:
            return "Sending";
        default:
            return ((st->flags & RECORDER_FLAG_FULL) != 0) ? "Full" : "Stopped";
    }
}

/*
 * Format the next recording of the chosen source takes, for the time left.
 */
static uint8_t nextFormat(void)
{
    if (rs->source == RECORDER_SOURCE_MIC)
        return recorder_rawFormat(true);

    switch (last_state.channel.mode) {
        case OPMODE_M17:
        case OPMODE_DMR2:
            return REC_FORMAT_CODEC2;
        case OPMODE_DMR:
            return REC_FORMAT_AMBE;
        default:
            return recorder_rawFormat(false);
    }
}

static void printTime(char *buf, const size_t size, const uint32_t seconds)
{
    snprintf(buf, size, "%lu:%02lu",
             (unsigned long)(seconds / SECONDS_PER_MINUTE),
             (unsigned long)(seconds % SECONDS_PER_MINUTE));
}

/*
 * Level of the WAV capture while recording, in 6 dB steps: the bits of
 * the loudest sample of the last block, 15 for full scale. Drawn under
 * the time where the screen leaves room for it.
 */
static void drawLevel(void)
{
    const uint16_t peak = recCapture_peak();
    const int16_t top = layout.line3_pos.y + 2;
    const int16_t bottomTop = layout.bottom_pos.y - layout.bottom_h;
    if (bottomTop < (top + LEVEL_BAR_H + 1))
        return;

    uint8_t bits = 0;
    for (uint16_t p = peak; p != 0; p >>= 1)
        bits++;

    const uint16_t width = CONFIG_SCREEN_WIDTH - (2 * layout.horizontal_pad);
    const uint16_t fill = (uint16_t)((width * bits) / LEVEL_BITS);
    const point_t start = { (int16_t)layout.horizontal_pad, top };
    gfx_drawRect(start, width, LEVEL_BAR_H, theme_color(THEME_DIM), false);
    if (fill > 0) {
        const bool loud = (bits >= LEVEL_BITS);
        gfx_drawRect(start, fill, LEVEL_BAR_H,
                     theme_color(loud ? THEME_WARNING : THEME_ACCENT), true);
    }
}

static void drawMain(void)
{
    struct recorderStatus st;
    char elapsed[12];
    char left[12];

    recorder_getStatus(&st);
    // A recording ends or a file goes: the list and the space change
    if ((rs->generation != fs_generation())
        || (rs->changes != recorder_changes()))
        loadList();

    // The status keeps the name of the last file once idle
    const bool busy = (st.state != RECORDER_IDLE) && (st.name[0] != '\0');
    const char *name = busy            ? st.name :
                       (rs->count > 0) ? rs->names[rs->selected] :
                                         "No recordings";
    const size_t frameBytes = recFile_frameSize(nextFormat());
    const uint32_t bytesPerSecond = frameBytes * FRAMES_PER_SECOND;

    printTime(elapsed, sizeof(elapsed), st.frames / FRAMES_PER_SECOND);
    printTime(left, sizeof(left),
              (bytesPerSecond > 0) ? (rs->freeBytes / bytesPerSecond) : 0);

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Recorder");
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_LEFT,
              theme_color(THEME_TEXT), "%s", stateName(&st));
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_RIGHT,
              theme_color(THEME_TEXT), "%s",
              (rs->source == RECORDER_SOURCE_MIC) ? "Mic" : "Radio");
    _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s", name);
    if (!busy && (rs->count > 0))
        gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%u/%u", rs->selected + 1,
                  rs->count);
    else
        gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", elapsed);
    // What stops it, while busy; else the time left
    const bool playing = (st.state == RECORDER_PLAYING)
                      || (st.state == RECORDER_SENDING);
    const bool recording =
        (st.flags & (RECORDER_FLAG_MANUAL | RECORDER_FLAG_MEMO)) != 0;
    if (recording && recCapture_running())
        drawLevel();

    if (rs->hasError)
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s", rs->error);
    else if (playing)
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "# stop");
    else if (recording)
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "Enter stop");
    else
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  theme_color(THEME_TEXT), "%s left", left);
}

static void drawSend(void)
{
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Send (TX)");
    _ui_printFitted(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    theme_color(THEME_TEXT), _ui_lineWidth(), "%s?",
                    rs->names[rs->selected]);
    gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
              theme_color(THEME_TEXT), "Enter: yes  Esc: no");
}

void _ui_drawRecorder(void)
{
    gfx_clearScreen();
    if (rs == NULL)
        return;

    if (rs->view == REC_VIEW_SEND)
        drawSend();
    else
        drawMain();
}

#endif // CONFIG_VOICE_RECORDER
