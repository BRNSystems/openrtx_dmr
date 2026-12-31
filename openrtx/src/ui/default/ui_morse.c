/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_MORSE_TRAINER

#include "core/graphics.h"
#include "core/morse_trainer.h"
#include "core/state.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "protocols/data/cw.h"
#include "ui/ui_default.h"
#include "ui/ui_field.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * Tools > More tools > Morse trainer, docs/specs/morse-trainer.md. The sound
 * is that of the key beeps: nothing is transmitted.
 */

#define TICK_US 25000U  ///< A pass of the UI thread, a vp_tick().
#define TONE_HZ 700U
#define PULSES_MAX 12U  ///< Of a character: 5 elements with their pauses.
#define START_TICKS 16U ///< Silence before a character.
#define RIGHT_TICKS 24U ///< How long the result is shown.
#define WRONG_TICKS 72U
#define TEXT_SIZE 32
#define LESSON_SHOWN 12 ///< Characters of the lesson on the screen.

/**
 * What the trainer is doing.
 */
enum morseStep {
    MORSE_PLAY = 0, ///< Sends the character, a key may be typed already.
    MORSE_LISTEN,   ///< Waits for the answer.
    MORSE_RESULT,   ///< Shows whether it was right.
};

/**
 * The tool, on the heap while it is open.
 */
struct morseTool {
    struct morseTrainer trainer;
    struct ook_pulse pulse[PULSES_MAX]; ///< The character sent.
    size_t pulses;
    size_t next;                        ///< Pulse to send next.
    uint16_t ticks; ///< Until the next pulse, or the end of the result.
    uint8_t step;   ///< enum morseStep.
    bool right;     ///< The last answer.
};

static struct morseTool *mt;

static void send(void)
{
    const char letter = mt->trainer.letter;

    mt->pulses = 0;
    cw_encode(&letter, 1, morseTrainer_wpm(state.settings.cwTrainSpeed),
              mt->pulse, PULSES_MAX, &mt->pulses);
    mt->next = 0;
    mt->ticks = START_TICKS;
    mt->step = MORSE_PLAY;
}

static void begin(void)
{
    morseTrainer_begin(&mt->trainer, state.settings.cwTrainLesson,
                       (uint32_t)getTick());
    send();
}

static int enter(void)
{
    mt = calloc(1, sizeof(*mt));
    if (mt == NULL)
        return -ENOMEM;

    begin();
    return 0;
}

static void leave(void)
{
    free(mt);
    mt = NULL;
}

static void changeLesson(const int change)
{
    const int lesson = mt->trainer.lesson + change;

    if ((lesson < 1) || (lesson > (int)MORSE_LESSONS))
        return;

    state.settings.cwTrainLesson = (uint8_t)lesson;
    begin();
}

static void answer(void)
{
    mt->right = morseTrainer_answer(&mt->trainer);
    mt->step = MORSE_RESULT;
    mt->ticks = mt->right ? RIGHT_TICKS : WRONG_TICKS;
}

static bool key(const kbd_msg_t msg, bool *home)
{
    (void)home;
    if (msg.keys & KEY_ESC)
        return false;

    if (msg.keys & (KEY_UP | KNOB_RIGHT)) {
        changeLesson(1);
    } else if (msg.keys & (KEY_DOWN | KNOB_LEFT)) {
        changeLesson(-1);
    } else if (mt->step == MORSE_RESULT) {
        // Enter does not wait for the next one
        if (msg.keys & KEY_ENTER)
            mt->ticks = 0;
    } else if (msg.keys & KEY_HASH) {
        send();
    } else if (msg.keys & KEY_ENTER) {
        answer();
    } else if (input_isNumberPressed(msg)) {
        morseTrainer_key(&mt->trainer, input_getPressedNumber(msg));
    }

    return true;
}

/*
 * One pulse: a tone, or its pause.
 */
static void sendPulse(void)
{
    if (mt->next >= mt->pulses) {
        mt->step = MORSE_LISTEN;
        return;
    }

    const struct ook_pulse *pulse = &mt->pulse[mt->next];
    // This pass counts as the first one of the pulse
    mt->ticks = (uint16_t)(pulse->duration_us / TICK_US) - 1U;
    if (pulse->carrier_on)
        vp_tone(TONE_HZ, mt->ticks + 1U);
    mt->next++;
}

static bool tick(void)
{
    if (mt->step == MORSE_LISTEN)
        return false;

    // The beep of a key before the first pulse delays it
    if ((mt->step == MORSE_PLAY) && (mt->next == 0) && vp_isBeeping())
        return false;

    if (mt->ticks > 0) {
        mt->ticks--;
        return false;
    }

    if (mt->step == MORSE_PLAY) {
        sendPulse();
        return mt->step == MORSE_LISTEN;
    }

    morseTrainer_next(&mt->trainer);
    send();
    return true;
}

static void drawLine(const uint8_t line, const color_t color, const char *text)
{
    point_t pos = layout.line1_pos;

    pos.y += (int16_t)(line * layout.menu_h);
    _ui_printFitted(pos, layout.menu_font, TEXT_ALIGN_CENTER, color,
                    _ui_lineWidth(), "%s", text);
}

static void draw(void)
{
    const struct morseTrainer *trainer = &mt->trainer;
    const color_t color = theme_color(THEME_TEXT);
    char text[TEXT_SIZE];
    size_t count;

    snprintf(text, sizeof(text), "Lesson %u, %u wpm", trainer->lesson,
             morseTrainer_wpm(last_state.settings.cwTrainSpeed));
    _ui_fieldTitle(text);

    // The newest characters of the lesson, if they do not all fit
    const char *letters = morseTrainer_letters(trainer->lesson, &count);
    const size_t first = (count > LESSON_SHOWN) ? (count - LESSON_SHOWN) : 0;
    snprintf(text, sizeof(text), "%s%.*s", (first > 0) ? ".." : "",
             (int)(count - first), letters + first);
    drawLine(0, theme_color(THEME_DIM), text);

    if (mt->step != MORSE_RESULT)
        snprintf(text, sizeof(text), "%s  %c",
                 (mt->step == MORSE_PLAY) ? "Listen" : "Type it",
                 (trainer->typed == '\0') ? '_' : trainer->typed);
    else if (mt->right)
        snprintf(text, sizeof(text), "Right:  %c", trainer->letter);
    else
        snprintf(text, sizeof(text), "No, it was  %c", trainer->letter);
    drawLine(2, theme_color(THEME_ACCENT), text);

    if (trainer->asked > 0) {
        snprintf(text, sizeof(text), "%u of %u, %lu%%", trainer->right,
                 trainer->asked,
                 (unsigned long)trainer->right * 100U / trainer->asked);
        drawLine(4, color, text);
    }
    drawLine(5, color, "# again, Ent answers");
}

const struct fieldTool ui_morseTool = {
    .name = "Morse trainer",
    .enter = enter,
    .leave = leave,
    .key = key,
    .draw = draw,
    .tick = tick,
};

#endif // CONFIG_MORSE_TRAINER
