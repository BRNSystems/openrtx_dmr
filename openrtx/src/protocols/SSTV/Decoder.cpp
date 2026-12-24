/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/SSTV/Decoder.hpp"
#include "protocols/SSTV/Discriminator.hpp"

#include <cstring>

using namespace SSTV;

constexpr size_t Decoder::MAX_WIDTH;

static constexpr uint32_t SAMPLES_PER_MS = Discriminator::OUTPUT_RATE / 1000;

// VIS start bit plus eight bits plus stop bit: 300 ms
static constexpr uint32_t VIS_LENGTH = 300 * SAMPLES_PER_MS;

// ns to 1/256 of a sample at 8 kHz: ns * 8000 * 256 / 1e9
static int32_t nsToPosition(const int64_t ns)
{
    return static_cast<int32_t>((ns * 256) / 125000);
}

/*
 * Barber, Appendix A: ColorByte = (Frequency - 1500) / 3.1372549, that is
 * 1500 Hz is 0 and 2300 Hz is 255.
 */
static uint8_t toByte(const int32_t frequency)
{
    const int32_t value = ((frequency - 1500) * 255) / 800;

    if (value < 0)
        return 0;
    if (value > 255)
        return 255;

    return static_cast<uint8_t>(value);
}

static uint8_t clampByte(const int32_t value)
{
    if (value < 0)
        return 0;
    if (value > 255)
        return 255;

    return static_cast<uint8_t>(value);
}

Decoder::Decoder(const uint16_t width, const uint16_t height,
                 const RowCallback callback, void *ctx)
    : callback(callback), ctx(ctx), width(width), height(height)
{
    reset();
}

Decoder::~Decoder()
{
}

void Decoder::reset()
{
    current = nullptr;
    ring.fill(0);
    newest = 0;
    cursor = 0;
    origin = 0;
    visStart = 0;
    leader = 0;
    leaderSaved = 0;
    visSum = 0;
    smoothSum = 0;
    visBits = 0;
    visHeaders = 0;
    visCode = 0;
    visActive = false;
    curScan = -1;
    accSum = 0;
    accCount = 0;
    emitted = false;
}

bool Decoder::sample(const int16_t frequency)
{
    emitted = false;
    smoothSum += frequency - ring[(newest - SMOOTH) % RING_SIZE];
    ring[newest % RING_SIZE] = frequency;
    hunt(static_cast<int16_t>(smoothSum / static_cast<int32_t>(SMOOTH)));
    newest++;

    while ((newest - cursor) > SEARCH_DELAY) {
        if (current != nullptr)
            decode(ring[cursor % RING_SIZE]);
        cursor++;
    }

    return emitted;
}

/*
 * VIS header, Barber "VIS Code and Robot calibration header": 1900 Hz
 * leader, 30 ms 1200 Hz start bit, seven data bits LSB first (1100 Hz = 1,
 * 1300 Hz = 0), even parity, 30 ms 1200 Hz stop bit. The 10 ms break
 * between the two leaders fails the start bit check. Works on the mean of
 * the last SMOOTH samples, so that noise does not break the leader.
 */
void Decoder::hunt(const int16_t frequency)
{
    if (visActive == false) {
        const int16_t offset = frequency - LEADER;
        if ((offset > -LEADER_WIDTH) && (offset < LEADER_WIDTH)) {
            leader++;
        } else if ((frequency < START_BELOW) && (leader >= LEADER_MIN)) {
            visActive = true;
            visStart = newest;
            visSum = 0;
            visBits = 0;
            leaderSaved = leader;
        } else {
            leader = (leader > LEADER_DECAY) ? (leader - LEADER_DECAY) : 0;
        }

        return;
    }

    const uint32_t elapsed = newest - visStart;
    const uint32_t slot = elapsed / VIS_SLOT;
    const uint32_t offset = elapsed % VIS_SLOT;

    if ((offset >= VIS_FROM) && (offset < VIS_TO))
        visSum += frequency;

    if (offset != (VIS_TO - 1))
        return;

    const int32_t average = visSum / static_cast<int32_t>(VIS_TO - VIS_FROM);
    visSum = 0;

    if (slot == 0) {
        // Not a start bit: a glitch or the break, keep the leader
        if (average >= SYNC_BELOW) {
            visActive = false;
            leader = leaderSaved;
        }

        return;
    }

    if (slot < (VIS_SLOTS - 1)) {
        if ((average < 1000) || (average > 1400)) {
            visActive = false;
            leader = 0;
            return;
        }

        if (average < 1200)
            visBits |= 1U << (slot - 1);

        return;
    }

    visActive = false;
    leader = 0;
    if (average >= SYNC_BELOW)
        return;

    const uint8_t code = visBits & 0x7F;
    uint8_t ones = 0;
    for (uint8_t i = 0; i < 8; i++)
        ones += (visBits >> i) & 1U;

    if ((ones & 1U) != 0)
        return;

    visCode = code;
    visHeaders++;

    const Mode *mode = findMode(code);
    if (mode != nullptr)
        startPicture(mode, visStart + VIS_LENGTH);
    else
        endPicture();
}

void Decoder::startPicture(const Mode *mode, const uint32_t start)
{
    current = mode;
    origin = start;
    for (size_t i = 0; i < mode->numScans; i++) {
        scanStart[i] = nsToPosition(mode->scans[i].start);
        scanLength[i] = nsToPosition(mode->scans[i].length);
    }

    period = nsToPosition(mode->period);
    syncLength = (mode->sync * SAMPLES_PER_MS + 500000) / 1000000;
    frame = (mode->firstFrame < 0) ? -1 : 0;
    frames = mode->lines / mode->linesPerFrame;
    frameStart = nsToPosition(mode->firstFrame);
    nextStart = frameStart + period;
    searched = false;
    misses = 0;
    lastRow = -1;
    curScan = -1;
    accSum = 0;
    accCount = 0;
    for (auto &channel : channels)
        channel.fill(0);
}

void Decoder::endPicture()
{
    current = nullptr;
    curScan = -1;
}

void Decoder::decode(const int16_t frequency)
{
    // Picture time of this sample, in 1/Q sample
    const int32_t time = static_cast<int32_t>(cursor - origin) * Q;

    if (time >= nextStart) {
        closeScan();
        frame++;
        if (frame >= frames) {
            endPicture();
            return;
        }

        frameStart = nextStart;
        nextStart = frameStart + period;
        searched = false;
    }

    if ((searched == false)
        && (time >= (nextStart - static_cast<int32_t>(SEARCH * Q)))) {
        searched = true;
        if (searchSync() == false) {
            endPicture();
            return;
        }
    }

    const int32_t inFrame = time - frameStart;
    int8_t scan = -1;
    for (uint8_t i = 0; i < current->numScans; i++) {
        if ((inFrame >= scanStart[i])
            && (inFrame < (scanStart[i] + scanLength[i]))) {
            scan = static_cast<int8_t>(i);
            break;
        }
    }

    if (scan < 0) {
        closeScan();
        return;
    }

    // Below 2^31: a frame is under 1 s, 2^21 in 1/Q sample, times width
    const uint16_t x = static_cast<uint16_t>(
        ((inFrame - scanStart[scan]) * width) / scanLength[scan]);

    if (scan != curScan) {
        closeScan();
        curScan = scan;
        curX = x;
    } else if (x != curX) {
        flushPixel();
        curX = x;
    }

    accSum += frequency;
    accCount++;
}

/*
 * Look for the next frame's sync around its expected start: the window of
 * sync length with the most samples below SYNC_BELOW. Its position is the
 * centre of the run of windows that reach the maximum. A sync that is not
 * found leaves the expected start in place.
 *
 * Returns false when too many syncs in a row were missed.
 */
bool Decoder::searchSync()
{
    const uint32_t expected = origin + static_cast<uint32_t>(nextStart / Q);
    const uint32_t from = expected - SEARCH;
    const uint32_t to = expected + SEARCH;

    uint32_t count = 0;
    for (uint32_t i = 0; i < syncLength; i++)
        count += (ring[(from + i) % RING_SIZE] < SYNC_BELOW) ? 1 : 0;

    uint32_t best = count;
    uint32_t first = from;
    uint32_t last = from;
    for (uint32_t pos = from + 1; pos <= to; pos++) {
        count -= (ring[(pos - 1) % RING_SIZE] < SYNC_BELOW) ? 1 : 0;
        count += (ring[(pos + syncLength - 1) % RING_SIZE] < SYNC_BELOW) ? 1 :
                                                                           0;
        if (count > best) {
            best = count;
            first = pos;
            last = pos;
        } else if (count == best) {
            last = pos;
        }
    }

    if ((best * 10) < (syncLength * 6)) {
        misses++;
        return misses < MAX_MISSES;
    }

    misses = 0;
    const uint32_t found = first + (last - first) / 2;
    nextStart = static_cast<int32_t>(found - origin) * Q;

    return true;
}

void Decoder::flushPixel()
{
    if (accCount == 0)
        return;

    const uint8_t channel = current->scans[curScan].channel;
    channels[channel][curX] = toByte(accSum / accCount);
    accSum = 0;
    accCount = 0;
}

void Decoder::closeScan()
{
    if (curScan < 0)
        return;

    flushPixel();
    const uint8_t emit = current->scans[curScan].emit;
    curScan = -1;
    if (emit != 0)
        emitLines(emit);
}

void Decoder::emitLines(const uint8_t count)
{
    for (uint8_t i = 0; i < count; i++) {
        const int32_t line = frame * current->linesPerFrame + i;
        if ((line < 0) || (line >= current->lines))
            continue;

        const int16_t row =
            static_cast<int16_t>((line * height) / current->lines);
        if (row == lastRow)
            continue;

        lastRow = row;
        convertLine(i);
        callback(ctx, static_cast<uint16_t>(row), rgb.data(), width);
        emitted = true;
    }
}

/*
 * Barber, Appendix B, Y/R-Y/B-Y to RGB (ITU BT.601 scaling; 0.003906 is
 * 1/256):
 *   R = (298.082 (Y - 16) + 408.583 (RY - 128)) / 256
 *   G = (298.082 (Y - 16) - 100.291 (BY - 128) - 208.12 (RY - 128)) / 256
 *   B = (298.082 (Y - 16) + 516.411 (BY - 128)) / 256
 */
void Decoder::convertLine(const uint8_t line)
{
    if (current->colorSpace == ColorSpace::RGB) {
        for (size_t x = 0; x < width; x++) {
            rgb[3 * x] = channels[RED][x];
            rgb[3 * x + 1] = channels[GREEN][x];
            rgb[3 * x + 2] = channels[BLUE][x];
        }

        return;
    }

    const auto &luma = channels[(line == 0) ? LUMA : LUMA_2];
    for (size_t x = 0; x < width; x++) {
        const int32_t y = 298 * (luma[x] - 16);
        const int32_t cr = channels[CHROMA_R][x] - 128;
        const int32_t cb = channels[CHROMA_B][x] - 128;

        rgb[3 * x] = clampByte((y + 409 * cr) / 256);
        rgb[3 * x + 1] = clampByte((y - 100 * cb - 208 * cr) / 256);
        rgb[3 * x + 2] = clampByte((y + 516 * cb) / 256);
    }
}
