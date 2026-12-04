// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ identities: the pseudo EUI-64 of a node the gateway knows only
 * by its Long RD ID (4.3a; doc/gateway/host-link.org, "Identity").
 *
 * Host and cloud name a node by its EUI-64; on air it has a Long RD ID
 * (TS 103 636-4 4.2.3.2). A node in the gateway's fleet table (`F`
 * frames) is named by its EUI-64 from there; any other node by
 *
 *   02:4f:4e:52:<Long RD ID, 4 octets big-endian>
 *
 * The first octet 0x02 has the U/L bit set and the I/G bit clear: a
 * locally administered unicast address (IEEE 802 / RFC 7042), so it
 * cannot collide with an EUI-64 from an IEEE-assigned block. 4f 4e 52
 * ("ONR") marks it as ours; node EUI-64s handed out by the lab tool
 * (plan task 5.1) must not start with these four octets. The reverse:
 * an EUI-64 with that prefix stands for the Long RD ID in its low four
 * octets, whether the fleet table knows the node or not.
 */

#ifndef ONRP_ID_H_
#define ONRP_ID_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_ID_EUI64_LEN 8U

/* The four leading octets of every pseudo EUI-64. */
extern const uint8_t onrp_id_pseudo_prefix[4];

/* The pseudo EUI-64 of a Long RD ID. */
void onrp_id_pseudo_eui(uint32_t long_id, uint8_t eui[ONRP_ID_EUI64_LEN]);

/* The Long RD ID a pseudo EUI-64 stands for; false if eui has not the
 * prefix or the ID is not a unicast Long RD ID (0, backend, broadcast). */
bool onrp_id_pseudo_long_id(const uint8_t eui[ONRP_ID_EUI64_LEN], uint32_t *long_id);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_ID_H_ */
