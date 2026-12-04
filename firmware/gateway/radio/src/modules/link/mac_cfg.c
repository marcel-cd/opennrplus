// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * mac_cfg.c — `!C` frames from the host: the MAC configuration keys that
 * differ from the firmware defaults (rule C2, plan 2.4;
 * doc/gateway/host-link.org):
 *
 *   '!' 'C' flags(1) version(4 LE) count(1) { key_len(1) key value(4 LE) } × count
 *
 * flags bit 0: the first frame of a set (start from nothing), bit 1: the
 * last (the set is complete). A set is collected over its frames and
 * handed on whole (LINK_EVENT_MAC_CFG); the MAC side checks and applies
 * it. A frame without a set started, or one that does not parse, drops
 * the set being collected.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>
#include <tybus/tybus.h>

#include "events.h"
#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define FLAG_FIRST 0x01U
#define FLAG_LAST  0x02U
#define HDR_LEN    (2U + 1U + 4U + 1U)

/* Link work queue only. */
static struct link_mac_kv pend[LINK_MAC_CFG_MAX];
static uint8_t n_pend;
static bool collecting;
static uint32_t pend_version;

/* The last complete set; under the mutex. */
static K_MUTEX_DEFINE(done_mutex);
static struct link_mac_kv done[LINK_MAC_CFG_MAX];
static int n_done = -1;
static uint32_t done_version;

static bool take_pairs(const uint8_t *p, size_t len, uint8_t count)
{
	size_t i = 0;

	for (uint8_t k = 0; k < count; k++) {
		if (i >= len) {
			return false;
		}

		uint8_t kl = p[i++];

		if (kl == 0 || kl > LINK_MAC_KEY_MAX || i + kl + 4U > len ||
		    n_pend >= LINK_MAC_CFG_MAX) {
			return false;
		}
		memcpy(pend[n_pend].key, &p[i], kl);
		pend[n_pend].key[kl] = '\0';
		i += kl;
		pend[n_pend].value = (int32_t)sys_get_le32(&p[i]);
		i += 4U;
		n_pend++;
	}
	return i == len;
}

void link_mac_cfg_on_frame(const uint8_t *f, size_t len)
{
	if (len < HDR_LEN) {
		LOG_WRN("!C with %u bytes — ignored", (unsigned)len);
		collecting = false;
		return;
	}

	uint8_t flags = f[2];
	uint32_t version = sys_get_le32(&f[3]);

	if (flags & FLAG_FIRST) {
		collecting = true;
		n_pend = 0;
		pend_version = version;
	}
	if (!collecting || version != pend_version) {
		LOG_WRN("!C v%u without its first frame — ignored", (unsigned)version);
		collecting = false;
		return;
	}
	if (!take_pairs(&f[HDR_LEN], len - HDR_LEN, f[7])) {
		LOG_WRN("!C v%u does not parse — the set is dropped", (unsigned)version);
		collecting = false;
		return;
	}
	if (!(flags & FLAG_LAST)) {
		return;
	}
	collecting = false;
	k_mutex_lock(&done_mutex, K_FOREVER);
	memcpy(done, pend, n_pend * sizeof(pend[0]));
	n_done = n_pend;
	done_version = pend_version;
	k_mutex_unlock(&done_mutex);
	tyBusPublish(LINK_EVENT_MAC_CFG, NULL, 0);
}

int link_mac_cfg_get(struct link_mac_kv *out, size_t cap, uint32_t *version)
{
	int n;

	k_mutex_lock(&done_mutex, K_FOREVER);
	n = n_done;
	if (n > 0) {
		n = (int)MIN((size_t)n, cap);
		memcpy(out, done, (size_t)n * sizeof(done[0]));
	}
	*version = done_version;
	k_mutex_unlock(&done_mutex);
	return n;
}
