// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What the update keeps across restarts, in Zephyr's settings (tree
 * "upd"), beside the node's "id/rec" and "mac/keys":
 *
 *   upd/key   the product's update key, AES-128 (16 octets), given once
 *             by cable (`update key`). TF-M's minimal profile has no
 *             protected storage: it has the protection of the node's
 *             other keys (plain flash). Read when needed, never kept in
 *             RAM, never logged: its key check value only.
 *   upd/file  the store holds a whole file (TS 103 874-4 4.2): version 1,
 *             its length (4) and image ID (2), little endian. Set when the
 *             entity reports it complete, gone when another transfer
 *             starts or the check fails; after a restart the node holds
 *             it again (onrp_node_update_hold()).
 *   upd/took  the file last taken into use: process (1), image ID (2),
 *             and how that ended (1): 0 in the second slot and a restart
 *             asked for, else the error's number without its sign (a record
 *             of 3 octets, from an older firmware: 0). Once per process and
 *             image (impl.): after the restart the network still says "take
 *             it into use", and a node that went back to its old image must
 *             not take it again and again; it says why instead (a take that
 *             failed for a missing or wrong key is not kept).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include "node_upd_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define FILE_V   1U
#define FILE_LEN 7U
#define TOOK_LEN 4U
#define TOOK_OLD 3U /* without how it ended */

static struct {
	bool file;
	uint32_t total;
	uint16_t image;
	bool took;
	uint8_t took_process;
	uint16_t took_image;
	uint8_t took_err; /* the error's number without its sign; 0: none */
} r;

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	uint8_t v[FILE_LEN];
	const char *next;

	if (settings_name_steq(name, "file", &next) && next == NULL) {
		r.file = len == FILE_LEN && read_cb(cb_arg, v, FILE_LEN) == (ssize_t)FILE_LEN &&
			 v[0] == FILE_V;
		r.total = r.file ? sys_get_le32(&v[1]) : 0U;
		r.image = r.file ? sys_get_le16(&v[5]) : 0U;
		return 0;
	}
	if (settings_name_steq(name, "took", &next) && next == NULL) {
		v[TOOK_OLD] = 0U;
		r.took = (len == TOOK_LEN || len == TOOK_OLD) &&
			 read_cb(cb_arg, v, len) == (ssize_t)len;
		r.took_process = r.took ? v[0] : 0U;
		r.took_image = r.took ? sys_get_le16(&v[1]) : 0U;
		r.took_err = r.took ? v[TOOK_OLD] : 0U;
		return 0;
	}
	return 0; /* "key": read when needed (node_upd_key_get()) */
}

SETTINGS_STATIC_HANDLER_DEFINE(onrp_upd, "upd", NULL, on_set, NULL, NULL);

int node_upd_rec_load(void)
{
	return settings_load_subtree("upd");
}

int node_upd_key_get(uint8_t key[UPD_KEY_LEN])
{
	ssize_t n = settings_load_one("upd/key", key, UPD_KEY_LEN);

	if (n != (ssize_t)UPD_KEY_LEN) {
		memset(key, 0, UPD_KEY_LEN);
		return n < 0 ? (int)n : -ENOENT;
	}
	return 0;
}

int node_upd_key_set(const uint8_t key[UPD_KEY_LEN])
{
	return settings_save_one("upd/key", key, UPD_KEY_LEN);
}

int node_upd_key_clear(void)
{
	return settings_delete("upd/key");
}

int node_upd_key_kcv(uint8_t kcv[UPD_KCV_LEN])
{
	uint8_t key[UPD_KEY_LEN];
	int err = node_upd_key_get(key);

	err = err != 0 ? err : upd_kcv(key, kcv);
	memset(key, 0, sizeof(key));
	return err;
}

bool node_upd_file_get(uint32_t *total, uint16_t *image)
{
	*total = r.total;
	*image = r.image;
	return r.file;
}

void node_upd_file_set(uint32_t total, uint16_t image)
{
	uint8_t v[FILE_LEN] = {FILE_V};
	int err;

	if (total == 0U && !r.file) {
		return; /* nothing kept: no flash write */
	}
	if (total != 0U && r.file && r.total == total && r.image == image) {
		return;
	}
	sys_put_le32(total, &v[1]);
	sys_put_le16(image, &v[5]);
	err = total != 0U ? settings_save_one("upd/file", v, sizeof(v))
			  : settings_delete("upd/file");
	if (err != 0) {
		LOG_ERR("update: keeping the file's record failed (%d)", err);
		return;
	}
	r.file = total != 0U;
	r.total = total;
	r.image = image;
}

bool node_upd_took(uint8_t process, uint16_t image, int *how)
{
	if (!r.took || r.took_process != process || r.took_image != image) {
		return false;
	}
	*how = -(int)r.took_err;
	return true;
}

void node_upd_took_set(uint8_t process, uint16_t image, int how)
{
	uint8_t v[TOOK_LEN] = {process};
	int err;

	sys_put_le16(image, &v[1]);
	v[TOOK_OLD] = (uint8_t)MIN(-how, UINT8_MAX);
	err = settings_save_one("upd/took", v, sizeof(v));
	if (err != 0) {
		LOG_ERR("update: keeping what was taken into use failed (%d)", err);
	}
	r.took = true;
	r.took_process = process;
	r.took_image = image;
	r.took_err = v[TOOK_OLD];
}
