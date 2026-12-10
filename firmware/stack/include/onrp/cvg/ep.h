// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG endpoint numbers of OpenNR+ (TS 103 636-5 V2.2.1 6.2.4.2, Annex A;
 * doc/stack/dlc.org, "Endpoints"; implementation choice W1 in
 * doc/architecture.org). Defines only, no code: the gateway host includes
 * this header too.
 *
 * Annex A leaves no value for an application of ours: the public range
 * (0x8000-0x84FF) holds only specifications ETSI registered, the company
 * range (0xA000-0xBFFF) needs an ETSI allocation. So OpenNR+ uses the
 * Free use range 0x0100-0x40FF ("recommended ... in closed systems and
 * during development", "the value selection ... should be randomized"):
 * one block drawn at random (2026-11-28), 0x1C6E-0x1C71. Each value
 * replaces a TinyFrame type of the old wire. A registered company block
 * would replace these before a public release (open point).
 */

#ifndef ONRP_CVG_EP_H_
#define ONRP_CVG_EP_H_

/* OpenNR+'s own messages: a nanopb-encoded onrp.mesh.Envelope
 * (proto/mesh-messages_001.proto) — the demo node's reports, its
 * diagnostics and info, the cloud's commands to it; the gateway and the
 * cloud read them. Was TinyFrame type 0x10. */
#define ONRP_CVG_EP_ENVELOPE   0x1C6EU
/* CoJP (RFC 9031): Join Request / Join Response between a pledge and the
 * JRC, opaque OSCORE bytes. Was TinyFrame type 0x43. Used from 4.3b. */
#define ONRP_CVG_EP_COJP       0x1C6FU
/* CoJP management (cloud-initiated OSCORE requests to a bonded node and
 * their answers). Was TinyFrame type 0x45. */
#define ONRP_CVG_EP_COJP_MGMT  0x1C70U
/* CoJP relay: a router as RFC 9031's Join Proxy, stateless, between its
 * pledges and the join server: {pledge EUI-64, CoJP message}
 * (<onrp/cvg/relay.h>, plan 4.5d-2). Needed with the routing: a pledge's
 * messages come over a plain link (J1) and must not go on as the
 * router's authenticated uplinks. Was TinyFrame type 0x44. */
#define ONRP_CVG_EP_COJP_RELAY 0x1C71U

/* OpenNR+'s own messages with QoS 1 (rule Q1, plan 4.5f): the same
 * content as on ONRP_CVG_EP_ENVELOPE, on a flow of its own — a CVG flow
 * has one service type (-5 6.2.2), and this one runs type 4 (ARQ,
 * 6.2.2.6). The next value after the block drawn 2026-11-28. */
#define ONRP_CVG_EP_ENVELOPE_Q1 0x1C72U
/* A node's word on the software update to the backend (TS 103 874-4 5.4:
 * "an indication to backend" on a vendor endpoint; plan 7.1c): its report
 * (doc/stack/update.org, "The node's report"), end to end like the app's. */
#define ONRP_CVG_EP_UPDATE_REPORT 0x1C73U
/* The app's own messages (plan 02 1.8): what a node's app sends, in its
 * own format (`mac send`'s text too); the gateway and the cloud pass them
 * on as they are, to the app's backend and back (doc/cloud/app-messages.org).
 * Its QoS 1 flow beside it, as above. The next values after those. */
#define ONRP_CVG_EP_APP        0x1C74U
#define ONRP_CVG_EP_APP_Q1     0x1C75U

/* ETSI-registered values (portal "DECT-2020 NR Endpoint Multiplexing
 * Addresses", read 2026-11-28). IPv6 is not handled; CDD and the update
 * are the stack's own (doc/stack/cdd.org, doc/stack/update.org): they go
 * hop by hop (routing type 101, <onrp/net.h>), never to the app. */
#define ONRP_CVG_EP_IPV6       0x8002U /* IPv6 datagrams (RFC 8200) */
#define ONRP_CVG_EP_IPV6_HC    0x8003U /* IPv6 with header compression (RFC 6282) */
#define ONRP_CVG_EP_CDD_REQ    0x8004U /* -5 Annex C Configuration Data Request */
#define ONRP_CVG_EP_CDD_RESP   0x8005U /* -5 Annex C Configuration Data Response */
/* TS 103 874-4 Annex A: the software update (OTA) — its messages (clause
 * 6) and its CDD data item (the OTA Control Element). Rule O1. */
#define ONRP_CVG_EP_OTA        0x8007U

#endif /* ONRP_CVG_EP_H_ */
