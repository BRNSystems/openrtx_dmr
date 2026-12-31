/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Reads the samples that "rtxctl.py ook capture" stored with the reader and
 * the decoders of the radio, and prints what they find: docs/specs/ook-rx.md.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unistd.h>
#include <vector>

#include "core/ook_rx.h"
#include "core/utils.h"
#include "protocols/data/OokReader.hpp"

static constexpr size_t WAV_HEADER = 44; ///< Of the files of rtxctl.py.
static constexpr uint32_t BLOCKS_PER_S = 50;

static void printHelp()
{
    puts("Usage: ook_replay_tool [-r rate] [-s sensitivity] [-t] file");
    puts("  file  WAV of rtxctl.py, or 16 bit samples without a header");
    puts("  -r    samples a second, without a header (default 24000)");
    puts("  -s    sensitivity 0 to 9 (default 4)");
    puts("  -t    print the on and off times too");
}

static bool readFile(const char *path, std::vector<int16_t> &samples,
                     uint32_t &rate)
{
    FILE *file = fopen(path, "rb");
    if (file == nullptr)
        return false;

    std::vector<uint8_t> bytes;
    uint8_t part[4096];
    size_t n;
    while ((n = fread(part, 1, sizeof(part), file)) > 0)
        bytes.insert(bytes.end(), part, part + n);
    fclose(file);

    size_t at = 0;
    if ((bytes.size() >= WAV_HEADER) && (memcmp(&bytes[0], "RIFF", 4) == 0)) {
        rate = getLe32(&bytes[24]);
        at = WAV_HEADER;
    }
    for (; (at + 1) < bytes.size(); at += 2)
        samples.push_back(static_cast<int16_t>(getLe16(&bytes[at])));

    return (rate >= BLOCKS_PER_S) && (rate <= 1000000);
}

static void replay(const std::vector<int16_t> &samples, const uint32_t rate,
                   const uint8_t sensitivity, const bool showTimes)
{
    const size_t block = rate / BLOCKS_PER_S;
    std::vector<int16_t> times(block);
    std::unique_ptr<struct ookCollector> collector(new struct ookCollector());
    OokReader reader(rate);
    reader.setSensitivity(sensitivity);

    for (size_t at = 0; (at + block) <= samples.size(); at += block) {
        const uint32_t ms = static_cast<uint64_t>(at) * 1000 / rate;
        const size_t count = reader.process(&samples[at], block, times.data(),
                                            times.size());

        for (size_t i = 0; i < count; i++) {
            struct ookMessage message;
            const enum ookFound found =
                ookCollector_add(collector.get(), times[i], ms, &message);

            if (showTimes)
                printf("%u.%03u %d\n", ms / 1000, ms % 1000, times[i]);
            if (found == OOK_FOUND_MESSAGE) {
                char text[OOK_RX_TEXT_SIZE];
                ookMessage_describe(&message, text, sizeof(text));
                printf("%u.%03u %s\n", ms / 1000, ms % 1000, text);
            } else if (found == OOK_FOUND_FRAME) {
                const struct ookTrain frame =
                    ookCollector_frame(collector.get());
                printf("%u.%03u Unknown:", ms / 1000, ms % 1000);
                for (size_t k = 0; k < frame.count; k++)
                    printf(" %d", frame.times[k]);
                puts("");
            }
        }
    }
    printf("noise %u, carrier at %d\n", reader.noiseLevel(),
           reader.carrierLevel());
}

int main(int argc, char *argv[])
{
    uint32_t rate = OokReader::SAMPLE_RATE;
    uint8_t sensitivity = OokReader::LEVEL_DEFAULT;
    bool showTimes = false;
    int option;

    while ((option = getopt(argc, argv, "r:s:th")) != -1) {
        switch (option) {
            case 'r':
                rate = strtoul(optarg, nullptr, 10);
                break;
            case 's':
                sensitivity = strtoul(optarg, nullptr, 10);
                break;
            case 't':
                showTimes = true;
                break;
            default:
                printHelp();
                return (option == 'h') ? 0 : -1;
        }
    }
    if (optind != (argc - 1)) {
        printHelp();
        return -1;
    }

    std::vector<int16_t> samples;
    if (!readFile(argv[optind], samples, rate)) {
        puts("Error: cannot read the file, or its rate is wrong");
        return -1;
    }

    replay(samples, rate, sensitivity, showTimes);
    return 0;
}
