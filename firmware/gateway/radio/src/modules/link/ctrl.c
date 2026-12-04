// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * ctrl.c — control frames of the host link (doc/gateway/host-link.org):
 * `?M` → `!M` identity, `?V` → `!V` versions (and `!A`, airtime.c; `!S`, settings.c), `!F` network config and
 * `!J` joining open / closed from the host, and the periodic `!H` heartbeat with its PHY / MAC state
 * (from tybus).
 */

#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <app_version.h>
#include <nrf_modem_at.h>

#include "events.h"
#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define NET_CFG_FRAME_LEN 44U

enum hb_state {
	HB_PHY_DOWN = 0,
	HB_PHY_UP = 1,
	HB_MAC_RUNNING = 2,
};

static struct k_work_delayable hb_work;
static atomic_t hb_state = ATOMIC_INIT(HB_PHY_DOWN);
static atomic_t hb_children; /* the MAC's children (gw_mac.c) */

void link_children_set(uint16_t n)
{
	atomic_set(&hb_children, n);
}

static K_MUTEX_DEFINE(cfg_mutex);
static struct link_net_cfg net_cfg;

/* ---- `!M`, `!V` ---------------------------------------------------------------- */

static void send_identity(void)
{
	uint8_t id[16];
	ssize_t n = hwinfo_get_device_id(id, sizeof(id));
	uint8_t out[2 + 16];

	out[0] = TAG_CTRL_REPLY;
	out[1] = 'M';
	if (n < 8) {
		memset(id, 0, 8);
	}
	/* The 64-bit device ID (FICR DEVICEID) as 16 hex characters. */
	for (int i = 0; i < 8; i++) {
		static const char hex[] = "0123456789abcdef";

		out[2 + 2 * i] = (uint8_t)hex[id[i] >> 4];
		out[3 + 2 * i] = (uint8_t)hex[id[i] & 0x0FU];
	}
	(void)link_send(out, sizeof(out));
}

/* Modem firmware version, e.g. "mfw-nr+-phy_nrf91x1_2.0.0". Empty if the
 * modem is down or doesn't answer AT+CGMR. */
size_t link_modem_fw_version(char *buf, size_t cap)
{
	char resp[64];

	if (nrf_modem_at_cmd(resp, sizeof(resp), "AT+CGMR") != 0) {
		buf[0] = '\0';
		return 0;
	}
	size_t n = strcspn(resp, "\r\n");

	n = MIN(n, cap - 1);
	memcpy(buf, resp, n);
	buf[n] = '\0';
	return n;
}

static void send_version(void)
{
	static const char fw[] = APP_VERSION_STRING;
	char mfw[48];
	size_t mfw_len = link_modem_fw_version(mfw, sizeof(mfw));
	uint8_t out[2 + 1 + 1 + sizeof(fw) + 1 + sizeof(mfw)];
	size_t fw_len = sizeof(fw) - 1;
	size_t pos = 0;

	out[pos++] = TAG_CTRL_REPLY;
	out[pos++] = 'V';
	out[pos++] = LINK_VERSION;
	out[pos++] = (uint8_t)fw_len;
	memcpy(&out[pos], fw, fw_len);
	pos += fw_len;
	out[pos++] = (uint8_t)mfw_len;
	memcpy(&out[pos], mfw, mfw_len);
	pos += mfw_len;

	(void)link_send(out, pos);
	LOG_INF("versions: link %u, firmware %s, modem %s", LINK_VERSION, fw,
		mfw_len ? mfw : "(unknown)");
	link_airtime_announce(); /* the airtime policies (4.7) */
	link_settings_announce(); /* what it was built with (4.10b) */
}

void link_announce_version(void)
{
	send_version();
}

/* ---- `!F` network config ------------------------------------------------------ */

static bool all_zero(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (p[i] != 0U) {
			return false;
		}
	}
	return true;
}

static void handle_net_cfg(const uint8_t *f, size_t len)
{
	if (len != NET_CFG_FRAME_LEN) {
		LOG_WRN("!F with %u bytes, expected %u — ignored", (unsigned)len,
			NET_CFG_FRAME_LEN);
		return;
	}
	struct link_net_cfg c = {
		.network_id = sys_get_le32(&f[2]),
		.sink_long_rd_id = sys_get_le32(&f[6]),
		.channel = sys_get_le16(&f[42]),
	};

	memcpy(c.key_cipher, &f[10], LINK_KEY_LEN);
	memcpy(c.key_integrity, &f[26], LINK_KEY_LEN);

	k_mutex_lock(&cfg_mutex, K_FOREVER);
	bool changed = !link_counters.cfg_received || memcmp(&c, &net_cfg, sizeof(c)) != 0;

	net_cfg = c;
	link_counters.cfg_received = true;
	k_mutex_unlock(&cfg_mutex);

	if (!changed) {
		return; /* idempotent */
	}
	/* Never log the keys themselves. */
	LOG_INF("network config: id 0x%08x, sink 0x%08x, channel %u, keys %s",
		c.network_id, c.sink_long_rd_id, c.channel,
		(all_zero(c.key_cipher, LINK_KEY_LEN) ||
		 all_zero(c.key_integrity, LINK_KEY_LEN)) ? "unset" : "set");
	if (!link_net_cfg_get(NULL)) {
		LOG_INF("configuration incomplete — MAC stays down");
	}
	tyBusPublish(LINK_EVENT_NET_CFG, NULL, 0);
}

bool link_net_cfg_received(void)
{
	return link_counters.cfg_received;
}

bool link_net_cfg_get(struct link_net_cfg *out)
{
	k_mutex_lock(&cfg_mutex, K_FOREVER);
	bool usable = link_counters.cfg_received && net_cfg.network_id != 0 &&
		      net_cfg.sink_long_rd_id != 0 &&
		      !all_zero(net_cfg.key_cipher, LINK_KEY_LEN) &&
		      !all_zero(net_cfg.key_integrity, LINK_KEY_LEN);

	if (out != NULL) {
		*out = net_cfg;
	}
	k_mutex_unlock(&cfg_mutex);
	return usable;
}

/* ---- `!J` joining (4.9) ---------------------------------------------------------- */

static link_join_cb_t join_cb;

void link_join_handler_set(link_join_cb_t cb)
{
	join_cb = cb;
}

static void handle_join(const uint8_t *f, size_t len)
{
	if (len != 2U + 4U || join_cb == NULL) {
		LOG_WRN("!J with %u bytes — ignored", (unsigned int)len);
		link_counters.unknown++;
		return;
	}
	join_cb(sys_get_le32(&f[2]));
}

/* ---- `!K` key pairs (5.5) ------------------------------------------------------- */

#define KEYS_FRAME_LEN (2U + 2U * (1U + 2U * LINK_KEY_LEN))

static link_keys_cb_t keys_cb;

void link_keys_handler_set(link_keys_cb_t cb)
{
	keys_cb = cb;
}

static void handle_keys(const uint8_t *f, size_t len)
{
	struct link_keys k;

	if (len != KEYS_FRAME_LEN || keys_cb == NULL || f[2] > 3U ||
	    (f[35] > 3U && f[35] != LINK_KEY_NONE)) {
		LOG_WRN("!K with %u bytes — ignored", (unsigned int)len);
		link_counters.unknown++;
		return;
	}
	k.seal_index = f[2];
	memcpy(k.seal_cipher, &f[3], LINK_KEY_LEN);
	memcpy(k.seal_integrity, &f[19], LINK_KEY_LEN);
	k.other_index = f[35];
	memcpy(k.other_cipher, &f[36], LINK_KEY_LEN);
	memcpy(k.other_integrity, &f[52], LINK_KEY_LEN);
	keys_cb(&k);
	memset(&k, 0, sizeof(k));
}

/* ---- Dispatch (link work queue) ------------------------------------------------ */

void link_ctrl_on_query(const uint8_t *f, size_t len)
{
	if (len >= 2 && f[1] == 'M') {
		send_identity();
	} else if (len >= 2 && f[1] == 'V') {
		send_version();
	} else if (len >= 2 && f[1] == 'D') {
		link_diag_on_query(f, len);
	} else {
		link_counters.unknown++;
	}
}

void link_ctrl_on_reply(const uint8_t *f, size_t len)
{
	if (len >= 2 && f[1] == 'F') {
		handle_net_cfg(f, len);
	} else if (len >= 2 && f[1] == 'C') {
		link_mac_cfg_on_frame(f, len);
	} else if (len >= 2 && f[1] == 'J') {
		handle_join(f, len);
	} else if (len >= 2 && f[1] == 'K') {
		handle_keys(f, len);
	} else {
		link_counters.unknown++;
	}
}

/* ---- `!H` heartbeat ------------------------------------------------------------ */

static void hb_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	uint8_t out[2 + 4 + 4 + 4 + 2 + 2 + 1];
	uint32_t uptime_s = (uint32_t)(k_uptime_get() / 1000);

	out[0] = TAG_CTRL_REPLY;
	out[1] = 'H';
	sys_put_le32(uptime_s, &out[2]);
	sys_put_le32(link_counters.rx_frames, &out[6]);
	sys_put_le32(link_counters.tx_frames, &out[10]);
	sys_put_le16((uint16_t)MIN(link_counters.crc_errors, UINT16_MAX), &out[14]);
	sys_put_le16((uint16_t)atomic_get(&hb_children), &out[16]);
	out[18] = (uint8_t)atomic_get(&hb_state);
	(void)link_send(out, sizeof(out));

	k_work_schedule_for_queue(&link_wq, &hb_work,
				  K_MSEC(CONFIG_ONRP_RADIO_LINK_HEARTBEAT_MS));
}

void link_hb_start(void)
{
	k_work_schedule_for_queue(&link_wq, &hb_work,
				  K_MSEC(CONFIG_ONRP_RADIO_LINK_HEARTBEAT_MS));
}

/* ---- tybus --------------------------------------------------------------------------- */

static void on_phy_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_PHY_UP);
}

static void on_phy_failed(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_PHY_DOWN);
}

static void on_mac_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_MAC_RUNNING);
}

static void on_mac_down(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_PHY_UP);
}

static const TyBusStateTableRow link_table[] = {
	{NULL, APP_EVENT_PHY_UP, NULL, on_phy_up, NULL, NULL, false},
	{NULL, APP_EVENT_PHY_FAILED, NULL, on_phy_failed, NULL, NULL, false},
	{NULL, APP_EVENT_MAC_UP, NULL, on_mac_up, NULL, NULL, false},
	{NULL, APP_EVENT_MAC_DOWN, NULL, on_mac_down, NULL, NULL, false},
};

static TyBusSubscriber link_sub =
	TB_SUBSCRIBER("link", link_table, TB_ROW_COUNT(link_table), NULL);

void link_ctrl_init(void)
{
	k_work_init_delayable(&hb_work, hb_handler);
	tyBusSubscribe(&link_sub);
}
