// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_removed_list — see join_removed_list.h. */

#include "join_removed_list.h"

#include <string.h>

#define VERSION 1U

bool join_removed_list_load(join_removed_list_t *l, const uint8_t *blob, size_t len)
{
	memset(l, 0, sizeof(*l));
	if (len < 2U || blob[0] != VERSION || blob[1] > JOIN_REMOVED_MAX ||
	    len != 2U + blob[1] * (size_t)JOIN_REMOVED_NODE_LEN) {
		return false;
	}
	for (unsigned int i = 0; i < blob[1]; i++) {
		const uint8_t *b = &blob[2U + i * JOIN_REMOVED_NODE_LEN];

		(void)join_removed_list_add(l, b, b[8] | b[9] << 8 | b[10] << 16 |
							  (uint32_t)b[11] << 24);
	}
	return true;
}

size_t join_removed_list_store(const join_removed_list_t *l, uint8_t *blob)
{
	blob[0] = VERSION;
	blob[1] = (uint8_t)l->count;
	for (unsigned int i = 0; i < l->count; i++) {
		uint8_t *b = &blob[2U + i * JOIN_REMOVED_NODE_LEN];

		memcpy(b, l->n[i].eui64, 8);
		for (int k = 0; k < 4; k++) {
			b[8 + k] = (uint8_t)(l->n[i].long_rd_id >> (8 * k));
		}
	}
	return 2U + l->count * (size_t)JOIN_REMOVED_NODE_LEN;
}

join_removed_node_t *join_removed_list_find(join_removed_list_t *l, const uint8_t eui64[8])
{
	for (unsigned int i = 0; i < l->count; i++) {
		if (memcmp(l->n[i].eui64, eui64, 8) == 0) {
			return &l->n[i];
		}
	}
	return NULL;
}

bool join_removed_list_add(join_removed_list_t *l, const uint8_t eui64[8], uint32_t long_rd_id)
{
	join_removed_node_t *n = join_removed_list_find(l, eui64);

	if (n == NULL) {
		if (l->count >= JOIN_REMOVED_MAX) {
			return false;
		}
		n = &l->n[l->count++];
	}
	memset(n, 0, sizeof(*n));
	memcpy(n->eui64, eui64, 8);
	n->long_rd_id = long_rd_id;
	return true;
}

bool join_removed_list_drop(join_removed_list_t *l, const uint8_t eui64[8])
{
	join_removed_node_t *n = join_removed_list_find(l, eui64);

	if (n == NULL) {
		return false;
	}
	*n = l->n[--l->count];
	memset(&l->n[l->count], 0, sizeof(l->n[0]));
	return true;
}

void join_removed_list_session(join_removed_list_t *l)
{
	for (unsigned int i = 0; i < l->count; i++) {
		l->n[i].told = false;
		l->n[i].listed = false;
	}
}

join_removed_due_t join_removed_list_due(join_removed_node_t *n, bool listed, uint32_t now_s)
{
	uint32_t since = now_s - n->told_s;

	if (!n->told) {
		n->listed = listed;
		return JOIN_REMOVED_TELL;
	}
	if (listed) {
		n->listed = true;
		return since >= JOIN_REMOVED_AGAIN_S ? JOIN_REMOVED_TELL : JOIN_REMOVED_WAIT;
	}
	return n->listed || since >= JOIN_REMOVED_SURE_S ? JOIN_REMOVED_GO : JOIN_REMOVED_WAIT;
}

void join_removed_list_told(join_removed_node_t *n, uint32_t now_s)
{
	n->told = true;
	n->told_s = now_s;
}
