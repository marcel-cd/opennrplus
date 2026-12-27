// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the text the data service makes of a received message
 * (src/net/net_fmt.c: onrp_net_rx_format(), for logs and shells): the
 * input's first octets are the message's sender, endpoint and numbers,
 * one the room for the text, the rest the message. What must hold: the
 * text stays inside its room and ends there, whatever the message's
 * octets are; the length told is the text's, or more when it was cut.
 */

#include <stdlib.h>
#include <string.h>

#include <onrp/net.h>

#include "fuzz_common.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size, 0};
	struct onrp_net_rx rx = {0};
	size_t cap, len;
	char *text;
	int n;

	if (size < 14U || size > 2048U) {
		return -1;
	}
	rx.src = (uint32_t)fuzz_u16(&in) << 16;
	rx.src |= fuzz_u16(&in);
	rx.peer = (uint32_t)fuzz_u16(&in) << 16;
	rx.peer |= fuzz_u16(&in);
	rx.ep = fuzz_u16(&in);
	rx.sn = fuzz_u16(&in);
	rx.has_sn = (rx.sn & 0x8000U) != 0;
	rx.segs = fuzz_u8(&in);
	rx.rssi_2 = (int16_t)(-(int)fuzz_u8(&in));
	cap = fuzz_u16(&in) % 600U;
	len = fuzz_left(&in);
	rx.data = fuzz_take(&in, &len);
	rx.len = len;
	/* Of the room's exact size: one octet written past it is a report. */
	text = malloc(cap + 1U);
	FUZZ_CHECK(text != NULL, "no memory");
	memset(text, 0x7F, cap + 1U);
	n = onrp_net_rx_format(&rx, text, cap);
	FUZZ_CHECK(n >= 0, "length %d", n);
	FUZZ_CHECK(text[cap] == 0x7F, "written past the room of %zu", cap);
	if (cap > 0) {
		FUZZ_CHECK(memchr(text, '\0', cap) != NULL, "the text does not end in its room");
		FUZZ_CHECK(strlen(text) <= (size_t)n, "%zu characters, %d told", strlen(text), n);
		for (size_t i = 0; text[i] != '\0'; i++) {
			FUZZ_CHECK(text[i] >= 0x20 && text[i] < 0x7F, "character 0x%02x in the text", text[i]);
		}
	}
	free(text);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const uint8_t text[] = {0x00, 0x00, 0x02, 0x01, 0x00, 0x00, 0x01, 0x00, 0x1C, 0x74,
				       0x80, 0x07, 0x02, 0x50, 0x00, 0xC8, 'h', 'e', 'l', 'l', 'o'};
	static const uint8_t octets[] = {0xFF, 0xFF, 0xFF, 0xFE, 0x00, 0x00, 0x01, 0x00, 0x80, 0x07,
					 0x00, 0x00, 0x01, 0x60, 0x00, 0x28, 0x00, 0x01, 0x7F, 0x80, 0xFF};

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	fuzz_seed("text", text, sizeof(text));
	fuzz_seed("octets", octets, sizeof(octets));
	fuzz_seeds_done();
}
