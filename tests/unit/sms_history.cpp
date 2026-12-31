/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <array>
#include <cerrno>
#include <cstring>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "protocols/data/sms_history.h"

static constexpr size_t FLASH_SIZE = SMS_HISTORY_SECTOR_SIZE
                                   * SMS_HISTORY_SECTOR_COUNT;
static std::array<uint8_t, FLASH_SIZE> flash;

static int fakeRead(void *, const uint32_t offset, void *data,
                    const size_t length)
{
    if ((offset + length) > flash.size())
        return -1;
    memcpy(data, flash.data() + offset, length);
    return 0;
}

static int fakeWrite(void *, const uint32_t offset, const void *data,
                     const size_t length)
{
    if ((offset + length) > flash.size())
        return -1;
    const auto *source = static_cast<const uint8_t *>(data);
    for (size_t i = 0U; i < length; i++) {
        if ((flash[offset + i] & source[i]) != source[i])
            return -1;
        flash[offset + i] &= source[i];
    }
    return 0;
}

static int fakeErase(void *, const uint32_t offset, const size_t length)
{
    if (((offset % SMS_HISTORY_SECTOR_SIZE) != 0U)
        || ((length % SMS_HISTORY_SECTOR_SIZE) != 0U)
        || ((offset + length) > flash.size()))
        return -1;
    memset(flash.data() + offset, 0xFF, length);
    return 0;
}

static struct sms_history_entry makeEntry(const uint32_t number)
{
    struct sms_history_entry entry = {};
    entry.source = number + 100U;
    entry.destination = 42U;
    entry.transport = SMS_TRANSPORT_RTTY;
    entry.text_length = 1U;
    entry.text[0] = (char)('A' + (number % 26U));
    return entry;
}

TEST_CASE("SMS history preserves newest entries across sector rollover",
          "[sms]")
{
    flash.fill(0xFFU);
    const struct sms_history_storage storage = { fakeRead, fakeWrite,
                                                 fakeErase };
    struct sms_history_store store;
    REQUIRE(sms_history_init(&store, &storage, nullptr) == 0);

    for (uint32_t i = 0U; i < SMS_HISTORY_CAPACITY + 4U; i++) {
        const struct sms_history_entry entry = makeEntry(i);
        REQUIRE(sms_history_append(&store, &entry) == 0);
    }

    struct sms_history_entry recent[5];
    size_t count = 0U;
    REQUIRE(sms_history_read_recent(&store, recent, 5U, &count) == 0);
    REQUIRE(count == 5U);
    REQUIRE(recent[0].sequence == SMS_HISTORY_CAPACITY + 3U);
    REQUIRE(recent[0].source == SMS_HISTORY_CAPACITY + 3U + 100U);
    REQUIRE(recent[4].sequence == SMS_HISTORY_CAPACITY - 1U);
}

TEST_CASE("SMS history keeps what became of a message sent", "[sms]")
{
    static_assert(SMS_HISTORY_RECORDS_PER_SECTOR
                          * (SMS_HISTORY_RECORD_SIZE + 1U)
                      <= SMS_HISTORY_SECTOR_SIZE,
                  "Room for a byte per record");
    flash.fill(0xFFU);
    const struct sms_history_storage storage = { fakeRead, fakeWrite,
                                                 fakeErase };
    struct sms_history_store store;
    REQUIRE(sms_history_init(&store, &storage, nullptr) == 0);

    uint16_t slots[SMS_HISTORY_RECORDS_PER_SECTOR + 1U];
    for (uint32_t i = 0U; i <= SMS_HISTORY_RECORDS_PER_SECTOR; i++) {
        struct sms_history_entry entry = makeEntry(i);
        entry.flags = (i == 3U) ? 0U : (uint8_t)SMS_HISTORY_SENT;
        REQUIRE(sms_history_append(&store, &entry) == 0);
        slots[i] = store.last;
    }

    REQUIRE(sms_history_set_delivery(&store, slots[0], SMS_DELIVERY_CONFIRMED)
            == 0);
    // No answer first, then a late one, and not back again
    REQUIRE(sms_history_set_delivery(&store, slots[1], SMS_DELIVERY_NO_ANSWER)
            == 0);
    const uint16_t last = slots[SMS_HISTORY_RECORDS_PER_SECTOR];
    REQUIRE(sms_history_set_delivery(&store, last, SMS_DELIVERY_NO_ANSWER)
            == 0);
    REQUIRE(sms_history_set_delivery(&store, last, SMS_DELIVERY_CONFIRMED)
            == 0);
    REQUIRE(sms_history_set_delivery(&store, last, SMS_DELIVERY_NO_ANSWER)
            == 0);
    REQUIRE(sms_history_set_delivery(&store, SMS_HISTORY_CAPACITY,
                                     SMS_DELIVERY_CONFIRMED)
            == -EINVAL);
    REQUIRE(sms_history_set_delivery(&store, 0U, SMS_DELIVERY_SENT) == -EINVAL);

    struct sms_history_entry read[4];
    size_t count = 0U;
    REQUIRE(sms_history_read_from(&store, slots[0], false, read, 4U, &count)
            == 0);
    REQUIRE(count == 4U);
    REQUIRE(read[0].delivery == SMS_DELIVERY_CONFIRMED);
    REQUIRE(read[1].delivery == SMS_DELIVERY_NO_ANSWER);
    REQUIRE(read[2].delivery == SMS_DELIVERY_SENT);
    REQUIRE(read[3].delivery == SMS_DELIVERY_SENT);
    REQUIRE(sms_history_read_recent(&store, read, 1U, &count) == 0);
    REQUIRE(read[0].delivery == SMS_DELIVERY_CONFIRMED);
}

TEST_CASE("SMS history skips interrupted records without erasing valid data",
          "[sms]")
{
    flash.fill(0xFFU);
    const struct sms_history_storage storage = { fakeRead, fakeWrite,
                                                 fakeErase };
    struct sms_history_store store;
    REQUIRE(sms_history_init(&store, &storage, nullptr) == 0);

    const struct sms_history_entry first = makeEntry(0U);
    REQUIRE(sms_history_append(&store, &first) == 0);
    flash[SMS_HISTORY_RECORD_SIZE] = 0x00U;

    const struct sms_history_entry second = makeEntry(1U);
    REQUIRE(sms_history_append(&store, &second) == 0);

    struct sms_history_entry recent[2];
    size_t count = 0U;
    REQUIRE(sms_history_read_recent(&store, recent, 2U, &count) == 0);
    REQUIRE(count == 2U);
    REQUIRE(recent[0].sequence == 1U);
    REQUIRE(recent[1].sequence == 0U);
}

TEST_CASE("SMS history persists APRS call signs", "[sms][aprs]")
{
    flash.fill(0xFFU);
    const struct sms_history_storage storage = { fakeRead, fakeWrite,
                                                 fakeErase };
    struct sms_history_store store;
    REQUIRE(sms_history_init(&store, &storage, nullptr) == 0);

    struct sms_history_entry entry = {};
    entry.transport = SMS_TRANSPORT_APRS;
    entry.text_length = 4U;
    memcpy(entry.text, "TEST", entry.text_length);
    strncpy(entry.source_call, "N0CALL-7", sizeof(entry.source_call) - 1U);
    strncpy(entry.destination_call, "K1ABC",
            sizeof(entry.destination_call) - 1U);
    REQUIRE(sms_history_append(&store, &entry) == 0);

    struct sms_history_entry recent[1];
    size_t count = 0U;
    REQUIRE(sms_history_read_recent(&store, recent, 1U, &count) == 0);
    REQUIRE(count == 1U);
    REQUIRE(recent[0].transport == SMS_TRANSPORT_APRS);
    REQUIRE(std::string(recent[0].source_call) == "N0CALL-7");
    REQUIRE(std::string(recent[0].destination_call) == "K1ABC");
    REQUIRE(std::string(recent[0].text) == "TEST");
}
/**
 * A history of count entries, numbered from 0, in an erased flash.
 */
static void fillHistory(struct sms_history_store *store, const uint32_t count)
{
    static const struct sms_history_storage storage = { fakeRead, fakeWrite,
                                                        fakeErase };

    flash.fill(0xFFU);
    REQUIRE(sms_history_init(store, &storage, nullptr) == 0);
    for (uint32_t i = 0U; i < count; i++) {
        const struct sms_history_entry entry = makeEntry(i);
        REQUIRE(sms_history_append(store, &entry) == 0);
    }
}

TEST_CASE("SMS history pages through the inbox", "[sms]")
{
    struct sms_history_store store;
    struct sms_history_span span;
    struct sms_history_entry page[8];
    size_t count = 0U;

    SECTION("Empty")
    {
        fillHistory(&store, 0U);
        REQUIRE(sms_history_span(&store, &span) == 0);
        REQUIRE(span.count == 0U);
        REQUIRE(sms_history_read_from(&store, 0U, true, page, 8U, &count) == 0);
        REQUIRE(count == 0U);
    }

    SECTION("Spread over sectors, the rest of the ring unused")
    {
        const uint32_t total = 100U;
        fillHistory(&store, total);
        REQUIRE(sms_history_span(&store, &span) == 0);
        REQUIRE(span.count == total);

        // Newest first, then on from the last one read
        REQUIRE(
            sms_history_read_from(&store, span.newest, true, page, 8U, &count)
            == 0);
        REQUIRE(count == 8U);
        REQUIRE(page[0].sequence == total - 1U);
        REQUIRE(page[7].sequence == total - 8U);
        REQUIRE(
            sms_history_read_from(&store, page[7].slot, true, page, 8U, &count)
            == 0);
        REQUIRE(page[0].sequence == total - 8U);

        // The oldest ones, and nothing beyond them
        REQUIRE(
            sms_history_read_from(&store, span.oldest, true, page, 8U, &count)
            == 0);
        REQUIRE(count == 1U);
        REQUIRE(page[0].sequence == 0U);
        REQUIRE(
            sms_history_read_from(&store, span.oldest, false, page, 8U, &count)
            == 0);
        REQUIRE(count == 8U);
        REQUIRE(page[7].sequence == 7U);

        // Nothing newer than the newest
        REQUIRE(
            sms_history_read_from(&store, span.newest, false, page, 8U, &count)
            == 0);
        REQUIRE(count == 1U);
    }

    SECTION("Ring wrapped round")
    {
        const uint32_t total = SMS_HISTORY_CAPACITY + 50U;
        fillHistory(&store, total);
        REQUIRE(sms_history_span(&store, &span) == 0);

        // A sector is erased ahead of the newest records
        const uint32_t erased = SMS_HISTORY_RECORDS_PER_SECTOR
                              - (50U % SMS_HISTORY_RECORDS_PER_SECTOR);
        REQUIRE(span.count == SMS_HISTORY_CAPACITY - erased);

        REQUIRE(
            sms_history_read_from(&store, span.newest, true, page, 8U, &count)
            == 0);
        REQUIRE(page[0].sequence == total - 1U);

        // Across the end of the ring, older and newer
        uint16_t slot = span.newest;
        uint32_t seen = 0U;
        uint32_t expected = total - 1U;
        do {
            REQUIRE(sms_history_read_from(&store, slot, true, page, 8U, &count)
                    == 0);
            for (size_t i = (seen == 0U) ? 0U : 1U; i < count; i++) {
                REQUIRE(page[i].sequence == expected);
                expected--;
                seen++;
            }
            slot = page[count - 1U].slot;
        } while (count == 8U);
        REQUIRE(seen == span.count);

        REQUIRE(
            sms_history_read_from(&store, span.oldest, false, page, 8U, &count)
            == 0);
        REQUIRE(count == 8U);
        REQUIRE(page[0].sequence == total - span.count);
        REQUIRE(page[7].sequence == total - span.count + 7U);
    }

    SECTION("Damaged records are skipped")
    {
        fillHistory(&store, 10U);
        flash[5U * SMS_HISTORY_RECORD_SIZE] = 0x00U;
        REQUIRE(sms_history_span(&store, &span) == 0);
        REQUIRE(span.count == 9U);
        REQUIRE(
            sms_history_read_from(&store, span.newest, true, page, 8U, &count)
            == 0);
        REQUIRE(count == 8U);
        REQUIRE(page[3].sequence == 6U);
        REQUIRE(page[4].sequence == 4U);
    }
}

TEST_CASE("SMS history erases no data that is not its own", "[sms]")
{
    static const uint8_t OTHER = 0x5AU;
    struct sms_history_store store;

    SECTION("An empty inbox over other data stays off")
    {
        fillHistory(&store, 0U);
        flash[SMS_HISTORY_SECTOR_SIZE - 1U] = OTHER;

        const struct sms_history_entry entry = makeEntry(0U);
        REQUIRE(sms_history_append(&store, &entry) == -EEXIST);
        REQUIRE(flash[SMS_HISTORY_SECTOR_SIZE - 1U] == OTHER);
        REQUIRE(sms_history_append(&store, &entry) == -EEXIST);

        struct sms_history_span span;
        REQUIRE(sms_history_span(&store, &span) == 0);
        REQUIRE(span.count == 0U);
    }

    SECTION("The ring stops before a sector of other data")
    {
        fillHistory(&store, SMS_HISTORY_RECORDS_PER_SECTOR);
        flash[SMS_HISTORY_SECTOR_SIZE + 5U] = OTHER;

        const struct sms_history_entry entry = makeEntry(99U);
        REQUIRE(sms_history_append(&store, &entry) == -EEXIST);
        REQUIRE(flash[SMS_HISTORY_SECTOR_SIZE + 5U] == OTHER);

        struct sms_history_span span;
        REQUIRE(sms_history_span(&store, &span) == 0);
        REQUIRE(span.count == SMS_HISTORY_RECORDS_PER_SECTOR);
    }

    SECTION("A sector with a damaged record is still the inbox's")
    {
        fillHistory(&store, SMS_HISTORY_CAPACITY);
        // Damage every record of the sector the next append erases
        for (size_t i = 0U; i < SMS_HISTORY_RECORDS_PER_SECTOR; i++)
            flash[(i * SMS_HISTORY_RECORD_SIZE) + 20U] ^= 0xFFU;

        const struct sms_history_entry entry = makeEntry(SMS_HISTORY_CAPACITY);
        REQUIRE(sms_history_append(&store, &entry) == 0);
    }
}
