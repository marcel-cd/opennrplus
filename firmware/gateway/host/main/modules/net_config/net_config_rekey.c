// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_rekey.c
 * @brief The phases of the owner's key changes (doc/architecture.org K2;
 *        the decisions: rekey_step.h; when they start and move on:
 *        net_config_rekey_run.c), the cloud's rekey.service.ts before:
 *   1. begin: a grace under way ends first; the next pair (Key Index + 1
 *      mod 4, random) beside the sealing one — the join server hands it
 *      out (NETCFG_EVENT_KEYS), the radio opens with both (`!K`). While a
 *      pair is handed out already, a new one takes its place under the
 *      same Key Index (a node removed since may have the other), and every
 *      node starts over: the nodes' records lose the index before the
 *      pair is stored (net_config_keys_forget_replaced()); a node takes
 *      the new pair over the one it has;
 *   2. switch: the radio seals with the next pair (`!F`, `!K`), the old
 *      one is the second pair;
 *   3. finish: the old pair goes.
 * The phase, its reason, the cloud's requests taken and a start that
 * waits are in NVS (radio/phase): after a restart the phase goes on, its
 * time from the start. The keys are the truth where the two differ (the
 * power went between their writes). Keys never logged.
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

/* Under net_config_lock(). */
static rekey_rec_t s_rec;
static bool s_unsaved;        /* NVS did not take it */
static int64_t s_since_us;    /* the phase began; 0 after a restart: the start */
static rekey_clock_t s_clock; /* the time it ran: nodes could be told */

rekey_rec_t *net_config_rekey_rec(void)
{
	return &s_rec;
}

void net_config_rekey_save(void)
{
	s_rec.ver = REC_VER;

	esp_err_t err = config_set_blob(CFG_NET_PHASE, &s_rec, sizeof(s_rec));

	s_unsaved = err != ESP_OK;
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "the key change's phase is not stored: %s", esp_err_to_name(err));
	}
}

void net_config_rekey_save_missed(void)
{
	if (s_unsaved) {
		net_config_rekey_save();
	}
}

uint32_t net_config_rekey_age_s(void)
{
	return (uint32_t)((esp_timer_get_time() - s_since_us) / 1000000LL);
}

uint32_t net_config_rekey_ran_s(bool runs)
{
	return rekey_clock_tick(&s_clock, esp_timer_get_time(), runs);
}

static void set_phase(rekey_phase_t phase, const char *reason)
{
	s_rec.phase = (uint8_t)phase;
	/* The switch hands in the record's own reason: it stays; a copy onto
	 * itself is undefined (POSIX.1-2024, strlcpy()). */
	if (reason != s_rec.reason) {
		strlcpy(s_rec.reason, reason, sizeof(s_rec.reason));
	}
	s_since_us = esp_timer_get_time();
	rekey_clock_start(&s_clock);
	net_config_rekey_save();
}

/* A switch that broke off between its two writes (net_config.c: the
 * rekey part first) left the old pair as the sealing one and as the
 * second one: it seals again, under the second one's Key Index — the
 * index it had. The next pair is lost: a new key change is due. (A
 * firmware that wrote the other way round left the next pair in both:
 * under the second one's index too.) true: it was so. */
static bool repair(void)
{
	net_config_net_t net;
	net_config_keys_t k;
	bool twice;

	net_config_keys_get(&k);
	twice = net_config_net_get(&net) && net_config_keys_twice(&net, &k);
	if (twice) {
		k.seal_index = k.other_index;
		k.other_index = NET_CONFIG_KEY_NONE;
		memset(k.other_cipher, 0, sizeof(k.other_cipher));
		memset(k.other_integrity, 0, sizeof(k.other_integrity));
		ESP_LOGW(TAG, "a key change broke off at its switch: Key Index %u again, the "
			      "change starts over", (unsigned)k.seal_index);
		if (net_config_role() == NET_CONFIG_OWNER) {
			s_rec.pending = 1u;
			strlcpy(s_rec.pending_reason, "the last one broke off",
				sizeof(s_rec.pending_reason));
			net_config_rekey_save(); /* first: the power may go again */
		}
		if (net_config_keys_change(&net, &k) == ESP_OK) {
			set_phase(REKEY_NONE, "");
		}
	}
	memset(&net, 0, sizeof(net));
	memset(&k, 0, sizeof(k));
	return twice;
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

	if (repair()) {
		return;
	}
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
	} else {
		(void)repair(); /* one of the two not stored */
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
		net_config_rekey_finish(); /* the old pair goes now: no node is on its way to the new one */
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
	net_config_rekey_where(out);
	net_config_unlock();
}

/* The phase as the stored keys show it, if the record says another one:
 * the power went after the keys were stored and before the phase was. */
static void phase_as_keys(void)
{
	net_config_keys_t k;
	rekey_phase_t ph;

	net_config_keys_get(&k);
	ph = rekey_phase_of(k.seal_index, k.other_index);
	memset(&k, 0, sizeof(k));
	if (net_config_role() == NET_CONFIG_OWNER && s_rec.phase != ph) {
		net_config_rekey_from_keys(s_rec.reason[0] != '\0' ? s_rec.reason : "carried on");
	}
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
	if (!repair()) {
		phase_as_keys();
	}
	s_since_us = 0; /* its time from the start */
	if (s_rec.phase != REKEY_NONE || s_rec.pending != 0u) {
		ESP_LOGI(TAG, "key change goes on: phase %u (%s)%s", (unsigned)s_rec.phase,
			 s_rec.reason, s_rec.pending != 0u ? ", a start waits" : "");
	}
	net_config_unlock();
	return net_config_rekey_run_init();
}
