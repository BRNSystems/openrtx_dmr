/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NET_ADDRESS_H
#define NET_ADDRESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The IP addresses the PC on USB Network sees, settings_t.netAddress. On the
 * air radio N always is 12.N, which other radios expect and which the short
 * headers of DMR need; the addresses of the PC are changed to those and back
 * at the cable.
 */

#define NET_ADDRESS_HOSTS 32        ///< Stations of the user's list.
#define NET_ADDRESS_FILE "/config/hosts.txt"
#define NET_ADDRESS_FILE_MAX 1024   ///< Bytes read of it.

/**
 * The addresses at the cable.
 */
struct netAddresses {
    uint32_t pc;
    uint32_t radio;
    uint32_t mask;
};

/**
 * What the addresses are with some settings, without setting them.
 *
 * @param mode: enum netAddressing.
 * @param own: address and prefix for NET_ADDRESS_OWN.
 * @param ownId: own DMR ID, 0 if there is none.
 * @param to: filled.
 * @return the mode, NET_ADDRESS_PRIVATE for an own address not valid.
 */
uint8_t netAddress_calculate(const uint8_t mode, const char *own,
                             const uint32_t ownId, struct netAddresses *to);

/**
 * Set the addresses, before a PC is served. Forgets the list.
 *
 * @param mode: enum netAddressing. An own address that is not valid is as
 * NET_ADDRESS_PRIVATE.
 * @param own: address and prefix for NET_ADDRESS_OWN.
 * @param ownId: own DMR ID, 0 if there is none.
 */
void netAddress_set(const uint8_t mode, const char *own, const uint32_t ownId);

/**
 * Add the user's list: lines of an address and a DMR ID, a # starts a
 * comment. Lines that are neither are left out.
 *
 * @param text: the list.
 * @param len: its length.
 * @return stations in the list, or -ENOMEM.
 */
int netAddress_addHosts(const char *text, const size_t len);

/**
 * Read a dotted address.
 *
 * @param text: the text.
 * @param ip: set to the address.
 * @return what follows it, NULL if there is none.
 */
const char *netAddress_read(const char *text, uint32_t *ip);

/**
 * Check an own address: a.b.c.d or a.b.c.d/prefix, of one computer. The
 * prefix is 8 to 29, 24 without one.
 *
 * @param text: the text.
 * @param ip: set to the address.
 * @param mask: set to the network mask.
 * @return true if it is valid.
 */
bool netAddress_parse(const char *text, uint32_t *ip, uint32_t *mask);

/**
 * @return the address of the PC.
 */
uint32_t netAddress_pc(void);

/**
 * @return the address of the radio itself at the cable.
 */
uint32_t netAddress_radio(void);

/**
 * @return the network mask.
 */
uint32_t netAddress_mask(void);

/**
 * @param id: a DMR ID.
 * @return its address at the cable; 12.id if it has no other.
 */
uint32_t netAddress_ofId(const uint32_t id);

/**
 * @param ip: an address at the cable.
 * @return the DMR ID behind it, 0 if there is none.
 */
uint32_t netAddress_toId(const uint32_t ip);

/**
 * Whether an address may be meant for this radio by a station that asks by
 * radio, whose PC has its own way to write addresses.
 *
 * @param ip: the address.
 * @param id: own DMR ID.
 * @param own: settings_t.netIp.
 * @return true if it is one of this radio.
 */
bool netAddress_isOwn(const uint32_t ip, const uint32_t id, const char *own);

/**
 * Change the addresses of an IPv4 packet, and the checksums over them, from
 * those on the air to those at the cable. Also of the packet inside an ICMP
 * error.
 *
 * @param packet: a valid packet or fragment.
 * @param len: its length.
 */
void netAddress_toCable(uint8_t *packet, const size_t len);

/**
 * As netAddress_toCable(), the other way.
 *
 * @param packet: a valid packet or fragment.
 * @param len: its length.
 */
void netAddress_toAir(uint8_t *packet, const size_t len);

#ifdef __cplusplus
}
#endif

#endif // NET_ADDRESS_H
