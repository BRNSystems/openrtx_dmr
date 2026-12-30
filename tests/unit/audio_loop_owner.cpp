/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <thread>

#include <SDL2/SDL.h>

#include "core/audio_loop.h"
#include "core/audio_path.h"

/*
 * A source that writes silence until the loop is stopped.
 */
static bool silence(int16_t *samples, size_t count)
{
    for (size_t i = 0; i < count; i++)
        samples[i] = 0;

    return true;
}

TEST_CASE("The audio loop answers only to the user that started it",
          "[audio][loop]")
{
    REQUIRE(setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    REQUIRE(SDL_Init(SDL_INIT_AUDIO) == 0);

    const pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_PROMPT);
    REQUIRE(path >= 0);
    REQUIRE(audioLoop_startSource(AUDIO_LOOP_RECORDER, path, 8000, silence)
            == 0);
    REQUIRE(audioLoop_busy());

    SECTION("Another user neither stops it nor starts a second")
    {
        REQUIRE(audioLoop_startSource(AUDIO_LOOP_USB_SOUND, path, 8000,
                                      silence)
                == -EBUSY);
        audioLoop_stop(AUDIO_LOOP_USB_SOUND);
        REQUIRE(audioLoop_busy());
        REQUIRE(audioLoop_running(AUDIO_LOOP_RECORDER));
        REQUIRE_FALSE(audioLoop_running(AUDIO_LOOP_USB_SOUND));

        audioLoop_stop(AUDIO_LOOP_RECORDER);
        REQUIRE_FALSE(audioLoop_busy());
        REQUIRE_FALSE(audioLoop_running(AUDIO_LOOP_RECORDER));
    }

    SECTION("The FM caller ID gives way to every other user")
    {
        audioLoop_stop(AUDIO_LOOP_RECORDER);
        REQUIRE(audioLoop_startSource(AUDIO_LOOP_FM_RX, path, 8000, silence)
                == 0);
        REQUIRE(audioLoop_running(AUDIO_LOOP_FM_RX));
        REQUIRE_FALSE(audioLoop_busy());

        REQUIRE(audioLoop_startSource(AUDIO_LOOP_USB_SOUND, path, 8000,
                                      silence)
                == 0);
        REQUIRE_FALSE(audioLoop_running(AUDIO_LOOP_FM_RX));
        audioLoop_stop(AUDIO_LOOP_FM_RX);
        REQUIRE(audioLoop_running(AUDIO_LOOP_USB_SOUND));

        REQUIRE(audioLoop_startSource(AUDIO_LOOP_FM_RX, path, 8000, silence)
                == -EBUSY);
        audioLoop_stop(AUDIO_LOOP_USB_SOUND);
        REQUIRE_FALSE(audioLoop_busy());
    }

    SECTION("Two threads stopping it at once free it once")
    {
        std::thread a([] { audioLoop_stop(AUDIO_LOOP_RECORDER); });
        std::thread b([] { audioLoop_stop(AUDIO_LOOP_RECORDER); });
        a.join();
        b.join();
        REQUIRE_FALSE(audioLoop_busy());
    }

    audioPath_release(path);
    SDL_Quit();
}
