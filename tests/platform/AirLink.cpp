/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "AirLink.hpp"

#include <algorithm>
#include <cerrno>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

static constexpr int16_t NO_SIGNAL_DBM = -127;

AirLink::AirLink()
    : fifoRead(0)
    , fifoCount(0)
    , clockMs(0)
    , txStartMs(0)
    , txSamples(0)
    , fd(-1)
    , rxLevel(NO_SIGNAL_DBM)
    , running(false)
{
}

AirLink::~AirLink()
{
    if (fd < 0)
        return;

    shutdown(fd, SHUT_RDWR);
    if (reader.joinable())
        reader.join();
    close(fd);
}

int AirLink::open(const char *host, const char *port)
{
    struct addrinfo hints = {};
    struct addrinfo *found;

    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &hints, &found) != 0)
        return -ENOENT;

    int ret = -ENOENT;
    for (struct addrinfo *a = found; (a != nullptr) && (fd < 0);
         a = a->ai_next) {
        const int sock = socket(a->ai_family, a->ai_socktype, 0);
        if ((sock >= 0) && (connect(sock, a->ai_addr, a->ai_addrlen) == 0)) {
            fd = sock;
            continue;
        }
        ret = -errno;
        if (sock >= 0)
            close(sock);
    }
    freeaddrinfo(found);
    if (fd < 0)
        return ret;

    const int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    running = true;
    reader = std::thread(&AirLink::readBlocks, this);
    return 0;
}

void AirLink::flush()
{
    std::lock_guard<std::mutex> lock(mutex);
    fifoCount = 0;
}

bool AirLink::receive(int16_t *samples, const size_t count)
{
    std::unique_lock<std::mutex> lock(mutex);

    news.wait(lock, [&] { return !running || (fifoCount >= count); });
    if (!running)
        return false;

    for (size_t i = 0; i < count; i++)
        samples[i] = fifo[(fifoRead + i) % fifo.size()];
    fifoRead = (fifoRead + count) % fifo.size();
    fifoCount -= count;
    return true;
}

bool AirLink::send(const int16_t *samples, const size_t count)
{
    std::unique_lock<std::mutex> lock(mutex);

    if (txSamples == 0)
        txStartMs = clockMs;
    txSamples += count;
    if (!writeMessage(Type::BASEBAND, samples, count))
        return false;

    const uint64_t sentMs = (txSamples * 1000) / TX_RATE;
    news.wait(lock, [&] {
        return !running || ((clockMs - txStartMs + AHEAD_MS) >= sentMs);
    });
    return running;
}

void AirLink::endTx(const bool now)
{
    std::unique_lock<std::mutex> lock(mutex);

    if (txSamples == 0)
        return;

    writeMessage(now ? Type::ABORT : Type::END, nullptr, 0);
    const uint64_t sentMs = now ? 0 : ((txSamples * 1000) / TX_RATE);
    const uint64_t end = now ? 0 : (txStartMs + sentMs + DELAY_MS);
    news.wait(lock, [&] { return !running || (clockMs >= end); });
    txSamples = 0;
}

int16_t AirLink::level() const
{
    std::lock_guard<std::mutex> lock(mutex);
    return rxLevel;
}

bool AirLink::isOpen() const
{
    std::lock_guard<std::mutex> lock(mutex);
    return running;
}

void AirLink::readBlocks()
{
    std::array<int16_t, MAX_BLOCK> block;
    struct Header header;

    while (readAll(&header, sizeof(header)) && (header.count <= block.size())
           && readAll(block.data(), header.count * sizeof(block[0]))) {
        std::lock_guard<std::mutex> lock(mutex);
        // Nobody reads while transmitting: the oldest goes
        for (size_t i = 0; i < header.count; i++) {
            fifo[(fifoRead + fifoCount) % fifo.size()] = block[i];
            if (fifoCount < fifo.size())
                fifoCount++;
            else
                fifoRead = (fifoRead + 1) % fifo.size();
        }
        rxLevel = header.level;
        clockMs += BLOCK_MS;
        news.notify_all();
    }

    std::lock_guard<std::mutex> lock(mutex);
    running = false;
    news.notify_all();
}

bool AirLink::readAll(void *data, const size_t len)
{
    size_t done = 0;

    while (done < len) {
        const ssize_t got = recv(fd, static_cast<uint8_t *>(data) + done,
                                 len - done, 0);
        if (got <= 0)
            return false;
        done += got;
    }
    return true;
}

bool AirLink::writeMessage(const Type type, const int16_t *samples,
                           const size_t count)
{
    struct Header header = {};
    struct iovec parts[2];
    struct msghdr message = {};
    const size_t len = sizeof(header) + (count * sizeof(*samples));

    header.type = static_cast<uint8_t>(type);
    header.count = count;
    parts[0] = { &header, sizeof(header) };
    parts[1] = { const_cast<int16_t *>(samples), count * sizeof(*samples) };
    message.msg_iov = parts;
    message.msg_iovlen = 2;
    return sendmsg(fd, &message, MSG_NOSIGNAL | MSG_WAITALL)
        == static_cast<ssize_t>(len);
}
