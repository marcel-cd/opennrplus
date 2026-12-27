// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The seed inputs of the robustness tests with random input (README.org):
 * a few valid inputs per target, made with the firmware's own encoders
 * where it has one. `sh seeds.sh` builds this and writes corpus/<target>/
 * seed-<name>; run it again when a format changes. */

#include "seeds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psa/crypto.h>

#include "modules/backup/backup_codec.h"
#include "modules/backup/backup_crypt.h"
#include "modules/radio_image/smp_cbor.h"
#include "modules/radio_image/smp_frame.h"
#include "modules/update/update_file.h"

void b_u8(struct buf *b, uint8_t v)
{
	if (b->n >= sizeof(b->d)) {
		fprintf(stderr, "seeds: a seed longer than the buffer\n");
		exit(1);
	}
	b->d[b->n++] = v;
}

void b_le16(struct buf *b, uint16_t v)
{
	b_u8(b, (uint8_t)v);
	b_u8(b, (uint8_t)(v >> 8));
}

void b_le32(struct buf *b, uint32_t v)
{
	b_le16(b, (uint16_t)v);
	b_le16(b, (uint16_t)(v >> 16));
}

void b_bytes(struct buf *b, const void *p, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		b_u8(b, ((const uint8_t *)p)[i]);
	}
}

void b_fill(struct buf *b, uint8_t v, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		b_u8(b, v);
	}
}

void b_text(struct buf *b, const char *s)
{
	b_bytes(b, s, strlen(s));
}

static void varint(struct buf *b, uint64_t v)
{
	for (; v >= 0x80U; v >>= 7) {
		b_u8(b, (uint8_t)(v | 0x80U));
	}
	b_u8(b, (uint8_t)v);
}

void pb_num(struct buf *b, uint32_t field, uint64_t v)
{
	varint(b, (uint64_t)field << 3);
	varint(b, v);
}

void pb_octets(struct buf *b, uint32_t field, const void *p, size_t n)
{
	varint(b, (uint64_t)field << 3 | 2U);
	varint(b, n);
	b_bytes(b, p, n);
}

void pb_msg(struct buf *b, uint32_t field, const struct buf *m)
{
	pb_octets(b, field, m->d, m->n);
}

void put(const char *target, const char *name, const struct buf *b)
{
	char path[128];
	FILE *f;

	snprintf(path, sizeof(path), "corpus/%s/seed-%s", target, name);
	f = fopen(path, "wb");
	if (f == NULL || fwrite(b->d, 1, b->n, f) != b->n || fclose(f) != 0) {
		fprintf(stderr, "seeds: %s not written (is there a folder corpus/%s?)\n", path, target);
		exit(1);
	}
}

/* A seed that is a text, or a few octets. */
static void text(const char *target, const char *name, const char *s, size_t n)
{
	struct buf b = {.n = 0};

	b_bytes(&b, s, n);
	put(target, name, &b);
}

#define TEXT(target, name, s) text(target, name, s, sizeof(s) - 1U)

static void setup_page(void)
{
	static const char token[] = "0123456789abcdef"; /* 16 octets */
	struct buf b = {.n = 0};

	TEXT("page_guard", "address", "192.168.1.59\0http://192.168.1.59");
	TEXT("page_guard", "name", "ONRP-GW-1A2B3C.local:80\0http://onrp-gw-1a2b3c.local:80");
	TEXT("page_guard", "stranger", "evil.example\0http://evil.example");
	/* Per step: what, which socket, how much later (ms). Three open, a
	 * fourth finds no place; one sends for 40 s; one closes. */
	TEXT("page_conn", "slow", "\0\0\0\0\0\1\0\0\0\2\0\0\0\3\0\0\2\0\x10\x27\2\0\x10\x27\2\0\x10\x27"
				  "\2\0\x10\x27\2\1\0\0\1\1\0\0\0\3\0\0\2\3\0\0");
	/* A form, three presses, the action carried out, its file fetched. */
	b_bytes(&b, "\0\0\0", 3);
	b_bytes(&b, token, 16);
	b_u8(&b, 0);
	for (int i = 0; i < 3; i++) {
		b_bytes(&b, "\1\x64\0\2\x64\0", 6);
	}
	b_bytes(&b, "\4\xd0\7", 3);       /* 2 s later: what the presses meant */
	b_bytes(&b, "\5\0\0\6\0\0\1", 7); /* taken; done, with a file */
	b_bytes(&b, "\7\0\0\0\x08\0\0\1\0\x08\0\0\0\x08\0\0\0", 17); /* look; fetch wrong, own, again */
	b_bytes(&b, "\x0a\0\0\x09\x60\xea", 6);
	put("page_confirm", "confirmed", &b);
	TEXT("page_confirm", "one-press", "\1\0\0\2\x64\0\4\xd0\7\3\0\0\x07\0\0\2\4abcd");
	/* Method and socket, the claimed length, the pieces, Host, Origin,
	 * Content-Type, the body. */
	TEXT("page_form", "remove", "\1\x16\0\x08\x09" "127.0.0.1\x10http://127.0.0.1\xff"
				    "eui64=0200000000000001");
	TEXT("page_form", "encoded", "\1\x12\0\xff\x0eonrp-gw-1a2b3c\xff\xffpass=a%41+b%2");
	TEXT("page_form", "restore",
	     "\3\xa0\0\x20\x05[::1]\xff\x29multipart/form-data; boundary=\"----X1\";"
	     "------X1\r\nContent-Disposition: form-data; name=\"pass\"\r\n\r\nsecret12\r\n"
	     "------X1\r\nContent-Disposition: form-data; name=\"file\"; filename=\"b.txt\"\r\n"
	     "\r\nONRP-BACKUP 1 8\nAAAA\n\r\n------X1--\r\n");
}

static void cloud(void)
{
	TEXT("cloud_url", "name", "cloud.example");
	TEXT("cloud_url", "lan", " http://192.168.1.10:3000");
	TEXT("cloud_url", "path", "HTTPS://cloud.example/x/");
	TEXT("cloud_url", "v6", "[fe80::1]:3000/api");
	TEXT("cloud_url", "no", "ftp://cloud.example");
	/* Per step: what, how much later (0.1 s). Fails, a session, fails. */
	TEXT("standing_rule", "broker", "\1\x0a\0\1\x0a\0\1\x0a\0\1\x0a\0\0\0\0\1\x0a\0\1\x0a\0\1\xb8\x0b"
					"\1\xb8\x0b");
}

static void images(void)
{
	struct buf b = {.n = 0};

	/* A host image's first octets: this firmware's, version 0.5.1. */
	b_u8(&b, 0xE9);
	b_fill(&b, 0, 31);
	b_le32(&b, 0xABCD5432U);
	b_fill(&b, 0, 12);
	b_text(&b, "0.5.1");
	b_fill(&b, 0, 27);
	b_text(&b, "onrp_gateway_host");
	b_fill(&b, 0, 15);
	put("gw_image_head", "this-firmware", &b);
	/* An MCUboot image: header, 16 octets, a protected area, the hash. */
	for (int prot = 0; prot < 2; prot++) {
		b.n = 0;
		b_le32(&b, 0x96f3b83dU);
		b_le32(&b, 0);
		b_le16(&b, 32);
		b_le16(&b, prot ? 12 : 0);
		b_le32(&b, 16);
		b_le32(&b, 0);
		b_bytes(&b, "\1\2\3\0\4\0\0\0", 8); /* version 1.2.3, build 4 */
		b_le32(&b, 0);
		b_fill(&b, 0x5A, 16);
		if (prot) {
			b_bytes(&b, "\x08\x69\x0c\0\x50\0\4\0\1\2\3\4", 12);
		}
		b_le16(&b, 0x6907);
		b_le16(&b, 4 + 4 + 2 + 4 + 32);
		b_bytes(&b, "\1\0\2\0\xAA\xBB\x10\0\x20\0", 10);
		b_fill(&b, 0x77, 32);
		put("mcuboot_tlv", prot ? "protected" : "plain", &b);
	}
	/* A node update file: where it is cut, its header, 4 octets. */
	b.n = 0;
	b_bytes(&b, "\x0c\0\0\0\0\4\x12\x34\2", 9);
	b_fill(&b, 0xC3, 16);
	b_text(&b, "abcd");
	put("update_file", "file", &b);
}

/* MCUboot's answers as its line brings them. */
static void smp(void)
{
	static const uint8_t list[] = {0xbf, 0x66, 'i', 'm', 'a', 'g', 'e', 's', 0x9f, 0xbf, 0x64, 's',
				       'l', 'o', 't', 0x00, 0x64, 'h', 'a', 's', 'h', 0x44, 1, 2, 3, 4,
				       0x67, 'v', 'e', 'r', 's', 'i', 'o', 'n', 0x65, '1', '.', '2', '.',
				       '3', 0xff, 0xff, 0xff};
	static const uint8_t off[] = {0xbf, 0x62, 'r', 'c', 0x00, 0x63, 'o', 'f', 'f', 0x19, 0x02,
				      0x00, 0xff};
	const struct {
		const char *name;
		const uint8_t *body;
		size_t len;
		uint8_t id;
	} a[] = {{"image-list", list, sizeof(list), SMP_ID_IMAGE_LIST},
		 {"upload", off, sizeof(off), SMP_ID_IMAGE_UPLOAD}};
	uint8_t pkt[SMP_OVERHEAD + 64];

	for (size_t i = 0; i < 2; i++) {
		struct buf b = {.n = 0};

		memcpy(&pkt[SMP_BODY_AT], a[i].body, a[i].len);
		b.n = smp_lines(pkt, smp_seal(pkt, 1, SMP_GROUP_IMAGE, 7, a[i].id, a[i].len),
				(char *)b.d, sizeof(b.d));
		put("smp", a[i].name, &b);
	}
}

static void join_server(void)
{
	struct buf b = {.n = 0};

	/* How long held, then an `N` frame and a `W` frame. */
	b_le32(&b, 100);
	b_u8(&b, 'N');
	b_le32(&b, 0x0101);
	b_le32(&b, 0x0205);
	b_bytes(&b, "\x74\x1c\1\7\0\2", 6);
	b_le32(&b, 250);
	b_le32(&b, 60000);
	b_text(&b, "hello");
	put("peer_frame", "message", &b);
	TEXT("peer_frame", "word", "\x64\0\0\0W\1\1\0\0\7\0\1\x60\xea\0\0");
	/* The stored list (its length in 4 octets, two nodes), then steps. */
	TEXT("join_removed_list", "two", "\7\1\2\2\0\0\0\0\0\0\1\1\1\0\0\2\0\0\0\0\0\0\2\2\1\0\0\0\0"
					 "\3\1\1\4\1\4\0\3\0\3\3\0\1\1\0\2\0\0\4\3\5");
	/* Heard, no record, unanswered six times, heard again, the cloud's. */
	TEXT("join_ask", "one-node", "\1\1\0\0\1\1\2\1\6\2\1\6\0\1\1\2\1\6\2\1\6\2\1\6\0\1\x3c\3\1\0\4\1\0"
				     "\5\1\0\x81\2\0\6\1\0");
	/* The gateway, a named ID, then records gone, cut, of an old version. */
	TEXT("join_records", "whole", "\1\x0f");
	TEXT("join_records", "damaged", "\x43\5\0\0\7\1\x20\x08\2\2\x09\3\x2e\1\7\x0c\2\0");
}

static void backup(void)
{
	static const uint8_t salt[BACKUP_SALT_LEN] = {1, 2, 3}, nonce[BACKUP_NONCE_LEN] = {9, 8, 7};
	static backup_t net = {.network_id = 0x5C3A91E7, .sink_long_rd_id = 1, .long_first = 0x100,
			       .long_last = 0x1FF, .count = 2};
	static uint8_t plain[BACKUP_PLAIN_MAX];
	struct buf b = {.n = 0};
	size_t n;

	memset(net.join_key, 0xA0, sizeof(net.join_key));
	for (unsigned int i = 0; i < net.count; i++) {
		net.node[i] = (backup_node_t){.long_rd_id = 0x100U + i, .model = 1, .how = 1};
		memset(net.node[i].eui64, (int)(i + 1U), 8);
		memset(net.node[i].x, 0x40, 32);
		memset(net.node[i].y, 0x60, 32);
	}
	n = backup_encode(&net, plain, sizeof(plain));
	b_bytes(&b, plain, n);
	put("backup", "plain", &b);
	if (psa_crypto_init() != PSA_SUCCESS ||
	    backup_seal(plain, n, "correct horse", 8, salt, nonce, (char *)b.d, sizeof(b.d), &b.n) != 0) {
		fprintf(stderr, "seeds: the backup file could not be made\n");
		exit(1);
	}
	put("backup", "file", &b);
}

int main(void)
{
	setup_page();
	cloud();
	images();
	smp();
	join_server();
	backup();
	seeds_cloud_cmd();
	seeds_slip();
	seeds_hello();
	return 0;
}
