// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Shared by the data service tests: a PT and the sink, the endpoints the
 * OpenNR+ firmwares serve.
 */

#ifndef ONRP_TEST_NET_H_
#define ONRP_TEST_NET_H_

#include <stdint.h>

#include <onrp/net.h>

#define PT_ID   0x12345678U
#define SINK_ID 0x00000001U
#define BACKEND 0xFFFFFFFEU

static const struct onrp_net_ep net_test_eps[] = {
	{ONRP_CVG_EP_ENVELOPE},
	{ONRP_CVG_EP_COJP},
};
#define NET_TEST_EPS 2U

extern struct onrp_net pt, sink;
/* "hello" from PT_ID to the backend, application endpoint, CVG SN 0, one
 * DLC PDU (DLC SN 0). */
extern const uint8_t net_hello_up[24];

/* Both instances fresh (the suites' before). */
void net_test_setup(void *f);
/* The payload to dst on ep (CVG SN sn) in one DLC PDU (DLC SN 0, Delay
 * 0), complete. */
int net_test_pdu(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t sn,
		 const char *payload, size_t len, uint8_t *out, size_t cap);

#endif /* ONRP_TEST_NET_H_ */
