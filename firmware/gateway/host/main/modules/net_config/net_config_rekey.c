// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_rekey.c
 * @brief The phases of the owner's key changes (doc/architecture.org K2;
 *        the decisions: rekey_step.h; when they start and move on:
 *        net_config_rekey_run.c), the cloud's rekey.service.ts before:
 *   1. begin: a grace under way ends first; the next pair (Key Index + 1
 *      mod 4, random) beside the sealing one — the join server hands it
 *      out (NETCFG_EVENT_KEYS), the radio opens with both (`!K`);
 *   2. switch: the radio seals with the next pair (`!F`, `!K`), the old
 *      one is the second pair;
 *   3. finish: the old pair goes.
 * The phase, its reason, the cloud's requests taken and a start that
 * waits are in NVS (radio/phase): after a restart the phase goes on, its
 * time from the start. Keys never logged.
 */

#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"

#include "config/config.h"
#include "net_config.h"
#include "net_config_priv.h"
#include "net_config_rekey_priv.h"
#include "rekey_step.h"

static const char *TAG = "net_config";

#define REC_VER 1U

_Static_assert(sizeof(rekey_rec_t) == 76, "CFG_NET_PHASE's size");

static rekey_rec_t s_rec;  /* under net_config_lock() */
static int64_t s_since_us; /* the phase began; 0 after a restart: the start */

rekey_rec_t *net_config_rekey_rec(void)
{
	return &s_rec;
}

void net_config_rekey_save(void)
{
	s_rec.ver = REC_VER;

	esp_err_t err = config_set_blob(CFG_NET_PHASE, &s_rec, sizeof(s_rec));

	if (err != ESP_OK) {
		ESP_LOGW(TAG, "the key change's phase is not stored: %s", esp_err_to_name(err));
	}
}

uint32_t net_config_rekey_age_s(void)
{
	return (uint32_t)((esp_timer_get_time() - s_since_us) / 1000000LL);
}

static void set_phase(rekey_phase_t phase, const char *reason)
{
	s_rec.phase = (uint8_t)phase;
	strlcpy(s_rec.reason, reason, sizeof(s_rec.reason));
	s_since_us = esp_timer_get_time();
	net_config_rekey_save();
}

void net_config_rekey_finish(void)
{
	net_config_net_t net;
	net_config_keys_t k;

	if (net_config_net_get(&net)) {
		net_config_keys_get(&k);
		k.other_index = NET_CONFIG_KEY_NONE;
		memset(k.other_cipher, 0, sizeof(k.other_cipher));
		memset(k.other_integrity, 0, sizeof(k.other_integrity));
		if (net_config_keys_change(&net, &k) == ESP_OK) {
			ESP_LOGI(TAG, "key change done: only Key Index %u from now on",
				 (unsigned)k.seal_index);
		}
		memset(&k, 0, sizeof(k));
	}
	memset(&net, 0, sizeof(net));
	set_phase(REKEY_NONE, "");
}

void net_config_rekey_switch(void)
{
	uint8_t c[NET_CONFIG_KEY_LEN], i[NET_CONFIG_KEY_LEN], old;
	net_config_net_t net;
	net_config_keys_t k;

	net_config_keys_get(&k);
	if (!net_config_net_get(&net) || k.other_index != rekey_next(k.seal_index)) {
		set_phase(REKEY_NONE, ""); /* no next pair to switch to */
		return;
	}
	old = k.seal_index;
	memcpy(c, net.key_cipher, sizeof(c));
	memcpy(i, net.key_integrity, sizeof(i));
	memcpy(net.key_cipher, k.other_cipher, sizeof(c));
	memcpy(net.key_integrity, k.other_integrity, sizeof(i));
	memcpy(k.other_cipher, c, sizeof(c));
	memcpy(k.other_integrity, i, sizeof(i));
	k.seal_index = k.other_index;
	k.other_index = old;
	if (net_config_keys_change(&net, &k) == ESP_OK) {
		set_phase(REKEY_GRACE, s_rec.reason);
		ESP_LOGI(TAG, "key change: the radio seals with Key Index %u, still opens %u",
			 (unsigned)k.seal_index, (unsigned)old);
	}
	memset(c, 0, sizeof(c));
	memset(i, 0, sizeof(i));
	memset(&net, 0, sizeof(net));
	memset(&k, 0, sizeof(k));
}

esp_err_t net_config_rekey_begin(const char *reason)
{
	net_config_net_t net;
	net_config_keys_t k;
	esp_err_t err;

	if (net_config_role() != NET_CONFIG_OWNER || !net_config_net_get(&net)) {
		return ESP_ERR_INVALID_STATE;
	}
	if (s_rec.phase == REKEY_GRACE) {
		net_config_rekey_finish(); /* the old pair goes now */
	}
	net_config_keys_get(&k);
	k.other_index = rekey_next(k.seal_index);
	esp_fill_random(k.other_cipher, sizeof(k.other_cipher));
	esp_fill_random(k.other_integrity, sizeof(k.other_integrity));
	err = net_config_keys_change(&net, &k);
	if (err == ESP_OK) {
		s_rec.pending = 0u;
		s_rec.pending_reason[0] = '\0';
		set_phase(REKEY_HANDING_OUT, reason);
		ESP_LOGI(TAG, "key change: Key Index %u handed out (%s)", (unsigned)k.other_index,
			 s_rec.reason);
	}
	memset(&net, 0, sizeof(net));
	memset(&k, 0, sizeof(k));
	return err;
}

void net_config_rekey_from_keys(const char *why)
{
	net_config_keys_t k;

	net_config_lock();
	net_config_keys_get(&k);

	rekey_phase_t ph = rekey_phase_of(k.seal_index, k.other_index);

	memset(&k, 0, sizeof(k));
	set_phase(ph, ph == REKEY_NONE ? "" : why);
	net_config_unlock();
}

void net_config_rekey_clear(void)
{
	net_config_lock();
	memset(&s_rec, 0, sizeof(s_rec));
	set_phase(REKEY_NONE, "");
	net_config_unlock();
}

void net_config_rekey_get(net_config_rekey_t *out)
{
	net_config_lock();
	*out = (net_config_rekey_t){
		.phase = s_rec.phase,
		.age_s = s_rec.phase != REKEY_NONE ? net_config_rekey_age_s() : 0u,
		.requests = s_rec.requests,
		.waiting = s_rec.pending != 0u,
		.followers = s_rec.followers,
		.followers_away = s_rec.away,
	};
	strlcpy(out->reason, s_rec.reason, sizeof(out->reason));
	strlcpy(out->waiting_reason, s_rec.pending_reason, sizeof(out->waiting_reason));
	net_config_unlock();
}

esp_err_t net_config_rekey_init(void)
{
	size_t len = 0;

	net_config_lock();
	if (config_get_blob(CFG_NET_PHASE, &s_rec, sizeof(s_rec), &len) != ESP_OK ||
	    len != sizeof(s_rec) || s_rec.ver != REC_VER || s_rec.phase > REKEY_GRACE) {
		memset(&s_rec, 0, sizeof(s_rec));
		net_config_rekey_from_keys("carried on"); /* a store from before the phases */
	}
	s_rec.reason[sizeof(s_rec.reason) - 1] = '\0';
	s_rec.pending_reason[sizeof(s_rec.pending_reason) - 1] = '\0';
	s_since_us = 0; /* its time from the start */
	if (s_rec.phase != REKEY_NONE || s_rec.pending != 0u) {
		ESP_LOGI(TAG, "key change goes on: phase %u (%s)%s", (unsigned)s_rec.phase,
			 s_rec.reason, s_rec.pending != 0u ? ", a start waits for the followers" : "");
	}
	net_config_unlock();
	return net_config_rekey_run_init();
}
