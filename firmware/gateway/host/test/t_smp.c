// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/radio_image/smp_frame.c: SMP over a serial line as MCUboot's
 * serial recovery reads and writes it (boot_serial.c: boot_serial_in_dec()
 * and boot_serial_output()). */

#include <string.h>

#include "check.h"
#include "modules/radio_image/smp_frame.h"
#include "modules/update/update_file.h"

static uint8_t got_body[SMP_RX_PKT_MAX];

/* Text through a receiver: the messages it gave, the last in *m (its body
 * copied to got_body). */
static int feed(smp_rx_t *rx, const char *s, size_t n, smp_msg_t *m)
{
	int whole = 0;
	smp_msg_t one;

	for (size_t i = 0; i < n; i++) {
		if (smp_rx_byte(rx, (uint8_t)s[i], &one)) {
			*m = one;
			memcpy(got_body, one.body, one.body_len);
			m->body = got_body;
			whole++;
		}
	}
	return whole;
}

static int b64(const char *in, const char *want)
{
	char out[64];
	uint8_t back[64];
	size_t n = smp_b64_encode((const uint8_t *)in, strlen(in), out);
	int d = smp_b64_decode(out, n, back, sizeof(back));

	return n == strlen(want) && memcmp(out, want, n) == 0 && d == (int)strlen(in) &&
	       memcmp(back, in, strlen(in)) == 0;
}

/* A packet by hand: header fields as given, body, its CRC. */
static size_t raw(uint8_t *p, uint16_t len_field, uint16_t hdr_len, const uint8_t *body, size_t n)
{
	uint16_t crc;

	p[0] = (uint8_t)(len_field >> 8);
	p[1] = (uint8_t)len_field;
	memcpy(&p[2], (const uint8_t[]){3, 0, (uint8_t)(hdr_len >> 8), (uint8_t)hdr_len, 0, 1, 9, 1}, 8);
	memcpy(&p[10], body, n);
	crc = update_crc16(0, &p[2], 8 + n);
	p[10 + n] = (uint8_t)(crc >> 8);
	p[11 + n] = (uint8_t)crc;
	return 12 + n;
}

int main(void)
{
	static uint8_t pkt[700];
	static uint8_t back[700];
	static char lines[SMP_LINES_LEN(700) + 300];
	static smp_rx_t rx;
	/* An upload's answer as MCUboot writes it: {"rc": 0, "off": 512} */
	static const uint8_t answer[] = {0xbf, 0x62, 'r', 'c', 0x00, 0x63, 'o', 'f', 'f', 0x19, 0x02, 0x00, 0xff};
	smp_msg_t m = {0};
	size_t n;
	size_t l;
	int d;

	CASE("base64: the examples of RFC 4648");
	CHECK(b64("", ""));
	CHECK(b64("f", "Zg=="));
	CHECK(b64("fo", "Zm8="));
	CHECK(b64("foo", "Zm9v"));
	CHECK(b64("foobar", "Zm9vYmFy"));

	CASE("base64 refused: a length not of 4, '=' not at the end, a stranger");
	CHECK(smp_b64_decode("Zg=", 3, back, sizeof(back)) < 0);
	CHECK(smp_b64_decode("Zg==Zm9v", 8, back, sizeof(back)) < 0);
	CHECK(smp_b64_decode("Z===", 4, back, sizeof(back)) < 0);
	CHECK(smp_b64_decode("Zm=v", 4, back, sizeof(back)) < 0);
	CHECK(smp_b64_decode("Zm9!", 4, back, sizeof(back)) < 0);
	CHECK(smp_b64_decode("Zm9vYmFy", 8, back, 5) < 0);

	CASE("an image list request: length, header, the empty map, CRC-16/XMODEM");
	pkt[SMP_BODY_AT] = 0xa0;
	n = smp_seal(pkt, SMP_OP_READ, SMP_GROUP_IMAGE, 7, SMP_ID_IMAGE_LIST, 1);
	CHECK(n == 13);
	CHECK(memcmp(pkt, (const uint8_t[]){0, 11, 0, 0, 0, 1, 0, 1, 7, 0, 0xa0}, 11) == 0);
	CHECK(update_crc16(0, &pkt[2], 11) == 0); /* MCUboot's check: 0 over message and CRC */

	CASE("in one line: 0x06 0x09, the base64, '\\n'");
	l = smp_lines(pkt, n, lines, sizeof(lines));
	CHECK(l == 2 + 20 + 1);
	CHECK(lines[0] == 0x06 && lines[1] == 0x09 && lines[l - 1] == '\n');
	d = smp_b64_decode(&lines[2], l - 3, back, sizeof(back));
	CHECK(d == 13 && memcmp(back, pkt, 13) == 0);

	CASE("too little room for the lines: none");
	CHECK(smp_lines(pkt, n, lines, SMP_LINES_LEN(n) - 1) == 0);

	CASE("600 octets: lines of 124 characters, 0x04 0x14 after the first, each decodes alone");
	for (size_t i = 0; i < 600; i++) pkt[SMP_BODY_AT + i] = (uint8_t)(i * 7);
	n = smp_seal(pkt, SMP_OP_WRITE, SMP_GROUP_IMAGE, 1, SMP_ID_IMAGE_UPLOAD, 600);
	l = smp_lines(pkt, n, lines, sizeof(lines));
	CHECK(n == 612 && l == SMP_LINES_LEN(612));
	{
		size_t at = 0;
		size_t got = 0;
		int count = 0;

		while (at < l) {
			const char *nl = memchr(&lines[at], '\n', l - at);
			size_t text = (size_t)(nl - &lines[at]) - 2u;

			CHECK(nl != NULL);
			CHECK(count == 0 ? lines[at] == 0x06 && lines[at + 1] == 0x09
					 : lines[at] == 0x04 && lines[at + 1] == 0x14);
			CHECK(text <= SMP_LINE_CHARS && text % 4u == 0);
			d = smp_b64_decode(&lines[at + 2], text, &back[got], sizeof(back) - got);
			CHECK(d > 0);
			got += (size_t)d;
			at += text + 3u;
			count++;
		}
		CHECK(count == 7 && got == n && memcmp(back, pkt, n) == 0);
	}

	CASE("more than the receiver holds (MCUboot's answers are short): dropped");
	smp_rx_reset(&rx);
	CHECK(feed(&rx, lines, l, &m) == 0);

	CASE("the receiver takes a packet of several lines back: header and body as sent");
	n = smp_seal(pkt, SMP_OP_WRITE, SMP_GROUP_IMAGE, 1, SMP_ID_IMAGE_UPLOAD, 400);
	l = smp_lines(pkt, n, lines, sizeof(lines));
	smp_rx_reset(&rx);
	CHECK(feed(&rx, lines, l, &m) == 1);
	CHECK(m.op == SMP_OP_WRITE && m.group == SMP_GROUP_IMAGE && m.seq == 1 &&
	      m.id == SMP_ID_IMAGE_UPLOAD && m.body_len == 400);
	CHECK(memcmp(m.body, &pkt[SMP_BODY_AT], 400) == 0);

	CASE("an answer between the radio's own frames and a line of noise: only it");
	memcpy(&pkt[SMP_BODY_AT], answer, sizeof(answer));
	n = smp_seal(pkt, 3, SMP_GROUP_IMAGE, 9, SMP_ID_IMAGE_UPLOAD, sizeof(answer));
	memcpy(lines, "\xc0?M\x12\x34\xc0noise\n", 12);
	l = 12 + smp_lines(pkt, n, &lines[12], sizeof(lines) - 12);
	memcpy(&lines[l], "\xc0!H\x01\xc0", 5);
	l += 5;
	smp_rx_reset(&rx);
	CHECK(feed(&rx, lines, l, &m) == 1);
	CHECK(m.op == 3 && m.seq == 9 && m.body_len == sizeof(answer));
	CHECK(memcmp(m.body, answer, sizeof(answer)) == 0);

	CASE("a wrong CRC: nothing");
	l = smp_lines(pkt, n, lines, sizeof(lines));
	lines[5] = lines[5] == 'A' ? 'B' : 'A';
	smp_rx_reset(&rx);
	CHECK(feed(&rx, lines, l, &m) == 0);

	CASE("a header whose length is not the body's, a length less than the text: nothing");
	n = raw(pkt, 8 + sizeof(answer) + 2, sizeof(answer) + 1, answer, sizeof(answer));
	l = smp_lines(pkt, n, lines, sizeof(lines));
	smp_rx_reset(&rx);
	CHECK(feed(&rx, lines, l, &m) == 0);
	n = raw(pkt, 8 + sizeof(answer), sizeof(answer), answer, sizeof(answer));
	l = smp_lines(pkt, n, lines, sizeof(lines));
	smp_rx_reset(&rx);
	CHECK(feed(&rx, lines, l, &m) == 0);

	CASE("the rest of a packet without its start: nothing; a new start after it: read");
	for (size_t i = 0; i < 100; i++) pkt[SMP_BODY_AT + i] = (uint8_t)i;
	n = smp_seal(pkt, 1, SMP_GROUP_IMAGE, 4, SMP_ID_IMAGE_LIST, 100);
	l = smp_lines(pkt, n, lines, sizeof(lines));
	{
		const char *second = (const char *)memchr(lines, '\n', l) + 1;
		size_t rest = l - (size_t)(second - lines);

		smp_rx_reset(&rx);
		CHECK(feed(&rx, second, rest, &m) == 0);
		CHECK(feed(&rx, lines, l, &m) == 1 && m.seq == 4 && m.body_len == 100);
	}

	CASE("a line longer than MCUboot's is skipped to its '\\n', the next one read");
	memset(lines, 'A', 200);
	lines[200] = '\n';
	lines[0] = 0x06;
	lines[1] = 0x09;
	l = 201 + smp_lines(pkt, n, &lines[201], sizeof(lines) - 201);
	smp_rx_reset(&rx);
	CHECK(feed(&rx, lines, l, &m) == 1 && m.seq == 4);

	return t_result("t_smp");
}
