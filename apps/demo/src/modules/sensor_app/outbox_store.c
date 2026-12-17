// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The events' outbox in flash (outbox.h): Zephyr settings, "ob/meta" (the
 * ring's epoch, the next number, the count of dropped events, the boot
 * counter) and "ob/e/<slot>" (an event), little-endian, fixed sizes. An
 * event costs two writes (itself, the next number), its confirmation one.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>

#include "outbox.h"

#define META_LEN 14U
#define REC_LEN  11U

static struct outbox_meta *ld_meta;
static struct outbox_rec *ld_recs;
static bool *ld_used;
static unsigned int ld_n;
static bool ld_has_meta;

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;
	uint8_t b[META_LEN];

	if (ld_meta == NULL) {
		return -ENOENT;
	}
	if (settings_name_steq(name, "meta", &next) && next == NULL) {
		if (len != META_LEN || read_cb(cb_arg, b, META_LEN) != (ssize_t)META_LEN) {
			return -EINVAL;
		}
		*ld_meta = (struct outbox_meta){
			.epoch = sys_get_le32(&b[0]), .next_seq = sys_get_le32(&b[4]),
			.lost = sys_get_le32(&b[8]), .boot = sys_get_le16(&b[12]),
		};
		ld_has_meta = true;
		return 0;
	}
	if (settings_name_steq(name, "e", &next) && next != NULL) {
		unsigned long slot = strtoul(next, NULL, 10);

		if (slot >= ld_n || len != REC_LEN ||
		    read_cb(cb_arg, b, REC_LEN) != (ssize_t)REC_LEN) {
			return -EINVAL;
		}
		ld_recs[slot] = (struct outbox_rec){
			.seq = sys_get_le32(&b[0]), .uptime_s = sys_get_le32(&b[4]),
			.boot = sys_get_le16(&b[8]), .kind = b[10],
		};
		ld_used[slot] = true;
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(outbox, "ob", NULL, on_set, NULL, NULL);

bool outbox_store_load(struct outbox_meta *m, struct outbox_rec *recs, bool *used,
		       unsigned int n)
{
	ld_meta = m;
	ld_recs = recs;
	ld_used = used;
	ld_n = n;
	ld_has_meta = false;
	(void)settings_subsys_init();
	(void)settings_load_subtree("ob");
	ld_meta = NULL;
	return ld_has_meta;
}

int outbox_store_meta(const struct outbox_meta *m)
{
	uint8_t b[META_LEN];

	sys_put_le32(m->epoch, &b[0]);
	sys_put_le32(m->next_seq, &b[4]);
	sys_put_le32(m->lost, &b[8]);
	sys_put_le16(m->boot, &b[12]);
	return settings_save_one("ob/meta", b, sizeof(b));
}

static void key_of(unsigned int slot, char *key, size_t cap)
{
	(void)snprintf(key, cap, "ob/e/%u", slot);
}

int outbox_store_put(unsigned int slot, const struct outbox_rec *r)
{
	uint8_t b[REC_LEN];
	char key[16];

	sys_put_le32(r->seq, &b[0]);
	sys_put_le32(r->uptime_s, &b[4]);
	sys_put_le16(r->boot, &b[8]);
	b[10] = r->kind;
	key_of(slot, key, sizeof(key));
	return settings_save_one(key, b, sizeof(b));
}

int outbox_store_del(unsigned int slot)
{
	char key[16];

	key_of(slot, key, sizeof(key));
	return settings_delete(key);
}
