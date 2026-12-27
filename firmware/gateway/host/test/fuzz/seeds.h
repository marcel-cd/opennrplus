// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What the files of the seed generator share (seeds.c): a buffer that
 * octets are appended to, and a file of the corpus written. */

#pragma once

#include <stddef.h>
#include <stdint.h>

struct buf {
	uint8_t d[4096];
	size_t n;
};

void b_u8(struct buf *b, uint8_t v);
void b_le16(struct buf *b, uint16_t v);
void b_le32(struct buf *b, uint32_t v);
void b_bytes(struct buf *b, const void *p, size_t n);
void b_fill(struct buf *b, uint8_t v, size_t n);
void b_text(struct buf *b, const char *s); /* without its NUL */

/* Protobuf, as it goes over the wire: a number, octets, a message. */
void pb_num(struct buf *b, uint32_t field, uint64_t v);
void pb_octets(struct buf *b, uint32_t field, const void *p, size_t n);
void pb_msg(struct buf *b, uint32_t field, const struct buf *m);

/* corpus/<target>/seed-<name>. */
void put(const char *target, const char *name, const struct buf *b);

/* seeds_msgs.c: the seeds of the targets that read protobuf messages. */
void seeds_cloud_cmd(void);
void seeds_slip(void);
void seeds_hello(void);
