// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The seeds of the targets that read messages (seeds.c): the cloud's over
 * MQTT, the radio's frames, the answers to a hello. Protobuf is written
 * here field by field (the numbers: proto/), so that a seed is what a
 * cloud or a node sends and not what this firmware's encoder makes. */

#include <string.h>

#include "modules/update/update_file.h"
#include "seeds.h"

static const uint8_t EUI[8] = {0x02, 0, 0, 0, 0, 0, 0, 0x01}; /* the member of slip_world.c */

/* A DownlinkEnvelope with this payload, behind the gateway's state and
 * the topic's number (fuzz_cloud_cmd.c). */
static void cloud_cmd(const char *name, uint8_t how, uint8_t topic, uint32_t field,
		      const struct buf *payload)
{
	struct buf b = {.n = 0};

	b_u8(&b, how);
	b_u8(&b, topic);
	pb_octets(&b, 2, "GW-01", 5);
	pb_msg(&b, field, payload);
	put("cloud_cmd", name, &b);
}

/* A NetworkConfig of this role for this network. */
static void network(const char *name, uint8_t how, uint32_t role, uint32_t network_id)
{
	struct buf m = {.n = 0}, mac = {.n = 0}, pair = {.n = 0}, key = {.n = 0};

	b_fill(&key, 0x5A, 32);
	pb_num(&mac, 1, 4);       /* MacConfig.version */
	pb_num(&pair, 1, 1);      /* MacKeyPair: Key Index 1 */
	pb_octets(&pair, 2, key.d, 16);
	pb_octets(&pair, 3, key.d, 16);
	pb_num(&m, 1, 3);
	pb_num(&m, 2, network_id);
	pb_octets(&m, 3, key.d, 16);
	pb_octets(&m, 4, key.d, 16);
	pb_num(&m, 5, 1);
	pb_num(&m, 6, 1671);
	pb_octets(&m, 9, key.d, 32);
	pb_num(&m, 10, 0x0100);
	pb_num(&m, 11, 0x01FF);
	pb_num(&m, 12, 600);
	pb_msg(&m, 14, &pair);
	pb_msg(&m, 15, &mac);
	pb_num(&m, 16, role);
	pb_num(&m, 17, 2);
	pb_num(&m, 18, 1);
	cloud_cmd(name, how, 0, 24, &m);
}

void seeds_cloud_cmd(void)
{
	struct buf m = {.n = 0}, in = {.n = 0}, key = {.n = 0};

	network("owner", 0, 0, 0x5C3A91E7);
	network("follower", 0, 1, 0x11223344);
	network("follower-with-nodes", 2, 1, 0x11223344); /* refused */
	network("restore", 8, 2, 0x11223344);
	b_fill(&key, 0x5A, 64);

	pb_num(&m, 1, 300); /* JoinCommand: joining open */
	cloud_cmd("join-open", 0, 1, 25, &m);
	m.n = 0;
	b_u8(&in, 1); /* a join record, format 1 (89 octets, member.h) */
	b_fill(&in, 0x11, 32);                 /* the two keys */
	b_fill(&in, 0x33, 13);                 /* the Common IV */
	b_bytes(&in, "\1\x4A\0\0\0\0\0\0", 8); /* Sender ID */
	b_fill(&in, 0, 8);                     /* Recipient ID: none */
	b_bytes(&in, "\5\3\0\0\0\0\0\0", 8);   /* the next number */
	b_fill(&in, 0, 13);                    /* the replay window */
	b_bytes(&in, "\1\1\7\0\0\0", 6);       /* holds 1, seals with 1, settings v7 */
	{
		struct buf rec = {.n = 0};

		pb_octets(&rec, 1, EUI, 8);
		pb_octets(&rec, 2, in.d, in.n);
		pb_octets(&rec, 3, key.d, 64);
		pb_num(&rec, 4, 0x0105);
		pb_num(&rec, 5, 1);
		pb_msg(&m, 2, &rec);
	}
	cloud_cmd("join-record", 0, 1, 25, &m);

	m.n = 0; /* DeviceCommandFrame: a message for a node, with a reference */
	pb_octets(&m, 1, EUI, 8);
	pb_octets(&m, 2, "\x08\x05", 2);
	pb_num(&m, 3, 1);
	pb_num(&m, 5, 9);
	cloud_cmd("device", 0, 2, 10, &m);
	m.n = 0;
	pb_octets(&m, 1, EUI, 8);
	pb_octets(&m, 4, "hello", 5);
	cloud_cmd("device-app", 0, 2, 10, &m);

	m.n = 0; /* PeerMessage, PeerWord */
	pb_num(&m, 1, 0x0101);
	pb_num(&m, 2, 0x0205);
	pb_num(&m, 3, 0x1C74);
	pb_num(&m, 4, 1);
	pb_num(&m, 5, 7);
	pb_num(&m, 7, 250);
	pb_num(&m, 8, 60000);
	pb_octets(&m, 9, "hello", 5);
	cloud_cmd("peer-message", 0, 3, 30, &m);
	m.n = 0;
	pb_num(&m, 1, 0x0101);
	pb_num(&m, 2, 7);
	pb_num(&m, 3, 1);
	cloud_cmd("peer-word", 0, 3, 31, &m);

	m.n = 0; /* UpdateControl, DiagCommand */
	pb_num(&m, 1, 1);
	pb_num(&m, 2, 0x1234);
	pb_num(&m, 3, 100);
	pb_num(&m, 4, 1);
	cloud_cmd("update-control", 0, 4, 27, &m);
	m.n = 0;
	pb_num(&m, 1, 600);
	pb_num(&m, 2, 30);
	cloud_cmd("diag", 0, 5, 26, &m);

	m.n = 0; /* DevicesRoster: a joined node, a blocked one */
	for (uint32_t state = 0; state < 4; state += 3) {
		struct buf e = {.n = 0};

		pb_octets(&e, 1, EUI, 8);
		pb_num(&e, 3, 1);
		pb_num(&e, 5, 0x0105);
		pb_num(&e, 6, state);
		pb_octets(&e, 7, key.d, 16);
		pb_msg(&m, 2, &e);
	}
	cloud_cmd("roster", 0, 6, 21, &m);
}

/* A frame of the radio's, for fuzz_slip.c's frames (its length first). */
static void frame(struct buf *b, const struct buf *f)
{
	b_le16(b, (uint16_t)f->n);
	b_bytes(b, f->d, f->n);
}

/* An `M` frame: the node, the endpoint, hops, delay, the message. */
static void m_frame(struct buf *b, uint16_t ep, const void *msg, size_t len)
{
	struct buf f = {.n = 0};

	b_u8(&f, 'M');
	b_bytes(&f, EUI, 8);
	b_le16(&f, ep);
	b_u8(&f, 2);
	b_le32(&f, 120);
	b_bytes(&f, msg, len);
	frame(b, &f);
}

#define FRAME(b, s) \
	do { \
		struct buf f_ = {.n = 0}; \
		b_bytes(&f_, s, sizeof(s) - 1U); \
		frame(b, &f_); \
	} while (0)

void seeds_slip(void)
{
	static const uint8_t message_1[] = {0x40, 0x02, 0x12, 0x34, 0xBB, '.', 'w', 'e', 'l', 'l', '-',
					    'k', 'n', 'o', 'w', 'n', 0x05, 'e', 'd', 'h', 'o', 'c',
					    0xFF, 0xF5, 0x01, 0x02};
	struct buf b = {.n = 0}, env = {.n = 0}, st = {.n = 0}, relay = {.n = 0};
	uint16_t crc;

	/* What the radio says of itself. */
	b_u8(&b, 0xC1);
	FRAME(&b, "!M0200000000000001");
	FRAME(&b, "!V\x0f\x05" "0.5.1\x05" "1.1.0");
	FRAME(&b, "!H\1\0\0\0\2\0\0\0\3\0\0\0\0\0\4\0\2");
	FRAME(&b, "!A\1\0\7default\7Default\x0f\x10\2\1\0");
	FRAME(&b, "!D\1\0\0\0\x08\1");
	FRAME(&b, "!S\0\1\x08\1");
	FRAME(&b, "?F");
	FRAME(&b, "X\1echo");
	FRAME(&b, "E\2\2\0\0\0\0\0\0\1\5\1\0\0");
	FRAME(&b, "R\1\0\1");
	FRAME(&b, "U\1\x34\x12\x10\0\0\0\x40\0");
	FRAME(&b, "N\1\1\0\0\5\2\0\0\x74\x1c\1\7\0\2\xfa\0\0\0\x60\xea\0\0hello");
	FRAME(&b, "W\1\1\0\0\7\0\1\x60\xea\0\0");
	put("slip", "radio", &b);

	/* What nodes and pledges send through it. */
	b.n = 0;
	b_u8(&b, 0xC1);
	pb_num(&st, 1, 100);     /* OnrpStatusReport.uptime_s */
	pb_num(&env, 1, 5);      /* Envelope.request_id */
	pb_msg(&env, 20, &st);
	m_frame(&b, 0x1C6E, env.d, env.n);
	m_frame(&b, 0x1C72, env.d, env.n);
	m_frame(&b, 0x1C74, "hello", 5);
	m_frame(&b, 0x1C6F, message_1, sizeof(message_1));
	m_frame(&b, 0x1C6F, "\x60\x44\x12\x34", 4); /* a member's answer, 2.04 */
	b_bytes(&relay, "\x02\xAA\0\0\0\0\0\x09", 8);
	b_bytes(&relay, message_1, sizeof(message_1));
	m_frame(&b, 0x1C71, relay.d, relay.n);
	m_frame(&b, 0x1C73, "\1\1\x12\x34\1\x32\3\0", 8);
	m_frame(&b, 0x1C70, "x", 1);
	put("slip", "nodes", &b);

	/* Octets as the line has them: a heartbeat with its CRC, between ENDs. */
	b.n = 0;
	b_bytes(&b, "\xC0!H\1\0\0\0\2\0\0\0\3\0\0\0\0\0\4\0\2", 20);
	crc = update_crc16(0xFFFF, &b.d[1], 19);
	b_le16(&b, crc);
	b_u8(&b, 0xC0);
	b_bytes(&b, "\xC0noise\xDB\xDC\xDB\xDD\xC0", 12);
	put("slip", "line", &b);
}

void seeds_hello(void)
{
	struct buf b = {.n = 0};

#define HELLO(name, s) \
	do { \
		b.n = 0; \
		b_bytes(&b, s, sizeof(s) - 1U); \
		put("hello", name, &b); \
	} while (0)
	/* The gateway, then per answer: how, and for a made one state and
	 * code, certificate and chain, port, host, proof, changes. */
	HELLO("new-added", "\x50\1\1\0\xb3\x22\0\0\0");
	HELLO("new-with-nodes", "\x52\1\1\0\xb3\x22\0\0\0");
	HELLO("new-paired", "\x60\1\1\0\xb3\x22\0\0\0");
	HELLO("new-accepted", "\xd2\1\1\0\xb3\x22\0\0\0");
	HELLO("added-renewed", "\x01\1\1\1\xb3\x22\0\0\0");
	HELLO("added-moved", "\x01\1\1\0\x5b\x07\x0c" "broker.local\0\0");
	HELLO("added-pending", "\x01\1\0\0\0\0\0\0\0");
	HELLO("added-refused-elsewhere", "\x15\0\1\2\0\0\0\0\0\0");
	HELLO("added-other-cloud", "\x15\0\1\x09\x13\xb3\x22\0\0\0");
	HELLO("added-other-key", "\x01\1\1\2\xb3\x22\0\0\0");
	HELLO("added-changed", "\x01\1\1\1\xb3\x22\0\0\2\x40\0\1\x80\1\x80");
	HELLO("added-not-found", "\x01\xcc\x09\0not found"); /* status 404 */
	HELLO("added-renewed-bad-status", "\x01\x81\1\1\xb3\x22\0\0\0"); /* 104 */
	HELLO("added-as-it-is", "\x01\2\2\0\x08\1");
	b.n = 0;
	b_bytes(&b, "\x01\1\3\0\0\0\0\x40", 8); /* replaced, with a proof nobody signed */
	b_fill(&b, 0x5A, 64);
	b_u8(&b, 0);
	put("hello", "added-replaced", &b);
#undef HELLO
}
