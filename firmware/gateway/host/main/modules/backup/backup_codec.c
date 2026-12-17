// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What a backup holds, as octets — see backup_codec.h. */

#include "backup_codec.h"

#include <errno.h>
#include <string.h>

static const uint8_t MAGIC[6] = {'O', 'N', 'R', 'P', 'B', 'K'};

static uint8_t *put(uint8_t *p, uint32_t v, unsigned int n)
{
	for (unsigned int i = 0; i < n; i++) {
		*p++ = (uint8_t)(v >> (8U * i));
	}
	return p;
}

static uint32_t get(const uint8_t **p, unsigned int n)
{
	uint32_t v = 0;

	for (unsigned int i = 0; i < n; i++) {
		v |= (uint32_t)(*p)[i] << (8U * i);
	}
	*p += n;
	return v;
}

static uint8_t *put_bytes(uint8_t *p, const uint8_t *src, size_t n)
{
	memcpy(p, src, n);
	return p + n;
}

static void get_bytes(const uint8_t **p, uint8_t *dst, size_t n)
{
	memcpy(dst, *p, n);
	*p += n;
}

size_t backup_encode(const backup_t *b, uint8_t *out, size_t cap)
{
	size_t len = BACKUP_HEAD_LEN + (size_t)b->count * BACKUP_NODE_LEN;
	uint8_t *p = out;

	if (b->count > BACKUP_NODES_MAX || cap < len) {
		return 0;
	}
	p = put_bytes(p, MAGIC, sizeof(MAGIC));
	*p++ = BACKUP_VERSION;
	p = put(p, b->network_id, 4);
	p = put(p, b->sink_long_rd_id, 4);
	p = put(p, b->long_first, 4);
	p = put(p, b->long_last, 4);
	p = put_bytes(p, b->join_key, sizeof(b->join_key));
	p = put(p, b->count, 2);
	for (uint16_t i = 0; i < b->count; i++) {
		const backup_node_t *n = &b->node[i];

		p = put_bytes(p, n->eui64, sizeof(n->eui64));
		p = put_bytes(p, n->x, sizeof(n->x));
		p = put_bytes(p, n->y, sizeof(n->y));
		p = put(p, n->long_rd_id, 4);
		p = put(p, n->model, 2);
		*p++ = n->how;
	}
	return (size_t)(p - out);
}

int backup_decode(const uint8_t *in, size_t len, backup_t *b)
{
	const uint8_t *p = in;

	memset(b, 0, sizeof(*b));
	if (len < BACKUP_HEAD_LEN || memcmp(p, MAGIC, sizeof(MAGIC)) != 0 ||
	    p[sizeof(MAGIC)] != BACKUP_VERSION) {
		return -EINVAL;
	}
	p += sizeof(MAGIC) + 1U;
	b->network_id = get(&p, 4);
	b->sink_long_rd_id = get(&p, 4);
	b->long_first = get(&p, 4);
	b->long_last = get(&p, 4);
	get_bytes(&p, b->join_key, sizeof(b->join_key));
	b->count = (uint16_t)get(&p, 2);
	if (b->count > BACKUP_NODES_MAX ||
	    len != BACKUP_HEAD_LEN + (size_t)b->count * BACKUP_NODE_LEN) {
		memset(b, 0, sizeof(*b));
		return -EINVAL;
	}
	for (uint16_t i = 0; i < b->count; i++) {
		backup_node_t *n = &b->node[i];

		get_bytes(&p, n->eui64, sizeof(n->eui64));
		get_bytes(&p, n->x, sizeof(n->x));
		get_bytes(&p, n->y, sizeof(n->y));
		n->long_rd_id = get(&p, 4);
		n->model = (uint16_t)get(&p, 2);
		n->how = *p++;
	}
	return 0;
}
