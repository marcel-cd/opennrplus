// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The world of t_keys.c and t_kept_out.c — see keys_world.h. The flash,
 * the nodes, the starts of the gateway; its surroundings: keys_stub.c. */

#include "keys_world.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "config/config.h"
#include "keys_stub.h"
#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_priv.h"
#include "modules/net_config/net_config_priv.h"

#define POWER_GONE 42

world_t *W;
void (*w_in_join)(void);
static int *s_failed;
static bool s_checks; /* w_truth() runs: the gateway is up */

/* ---- The truth, looked at after every write and every tick -------------- */

/* The pair the gateway has under this Key Index, as it will go on with
 * it: a switch that broke off leaves the old pair in both places. */
static bool stored_pair(uint8_t index, uint8_t out[32])
{
	net_config_net_t n;
	net_config_keys_t k;

	if (!net_config_net_get(&n)) {
		return false;
	}
	net_config_keys_get(&k);
	if (index == k.seal_index && !net_config_keys_twice(&n, &k)) {
		memcpy(out, n.key_cipher, 16);
		memcpy(&out[16], n.key_integrity, 16);
		return true;
	}
	memcpy(out, k.other_cipher, 16);
	memcpy(&out[16], k.other_integrity, 16);
	return index == k.other_index;
}

bool w_has(int n, uint8_t index)
{
	uint8_t pair[32];

	return index < 4U && stored_pair(index, pair) && W->node[n].has[index] &&
	       memcmp(W->node[n].pair[index], pair, 32) == 0;
}

/* The node's place in the registry's flash (its lock may be taken now). */
static bool registered(int n)
{
	for (int i = 0; i < W_FLASH; i++) {
		if (W->flash[i].used && strncmp(W->flash[i].key, "nodes0/n0", 9) == 0 &&
		    memcmp(&W->flash[i].blob[1], W->node[n].eui64, 8) == 0) {
			return true;
		}
	}
	return false;
}

static void truth(void)
{
	struct onrp_member_state st;
	uint8_t pair[32];

	for (int n = 0; s_checks && n < W->nodes; n++) {
		if (registered(n) && join_osc_state(W->node[n].id, &st) &&
		    st.hold != ONRP_MEMBER_NONE && stored_pair(st.hold, pair) &&
		    !w_has(n, st.hold)) {
			W->lies++;
		}
	}
}

bool w_in(int n)
{
	const w_node_t *d = &W->node[n];

	return d->has[W->radio_seal] &&
	       memcmp(d->pair[W->radio_seal], W->radio_pair[0], 32) == 0;
}

/* ---- The flash --------------------------------------------------------- */

static void power_gone(void)
{
	W->failed = *s_failed;
	fflush(stdout);
	_exit(POWER_GONE);
}

/* Before a write: the power may go, the write may fail. */
bool stub_write(void)
{
	W->writes++;
	if (W->cut != 0 && W->writes == W->cut) {
		power_gone();
	}
	return W->fail == 0 || W->writes != W->fail;
}

int stub_flash_at(const char *key)
{
	for (int i = 0; i < W_FLASH; i++) {
		if (W->flash[i].used && strcmp(W->flash[i].key, key) == 0) {
			return i;
		}
	}
	return -1;
}

esp_err_t stub_flash_set(const char *key, const void *v, size_t len)
{
	int i = stub_flash_at(key);

	for (int k = 0; i < 0 && k < W_FLASH; k++) {
		i = W->flash[k].used ? -1 : k;
	}
	if (i < 0 || len > sizeof(W->flash[0].blob) || strlen(key) >= sizeof(W->flash[0].key)) {
		printf("  FAILED: the test's flash is too small for %s\n", key);
		abort();
	}
	if (!stub_write()) {
		return ESP_FAIL;
	}
	W->flash[i].used = true;
	strcpy(W->flash[i].key, key);
	memcpy(W->flash[i].blob, v, len);
	W->flash[i].len = len;
	truth();
	return ESP_OK;
}

/* ---- A start of the gateway -------------------------------------------- */

static void boot(void)
{
	esp_err_t err = net_config_init();

	join_osc_init();
	err = err == ESP_OK ? join_registry_init() : err;
	s_checks = true;
	err = err == ESP_OK ? join_removed_init() : err;
	if (err != ESP_OK) {
		printf("  FAILED: the gateway does not start\n");
		abort();
	}
	join_roster_init();
	join_events_init();
	join_need_start();
	stub_up();
	tyBusPublish(SLIP_EVENT_LINK_ALIVE, NULL, 0);
	stub_bus();
	if (W->session) {
		w_session(true);
	}
}

bool w_run(void (*scene)(void), int *failed)
{
	int status = 0;

	fflush(stdout);
	s_failed = failed;
	W->failed = *failed;

	pid_t child = fork();

	if (child == 0) {
		boot();
		scene();
		W->failed = *failed;
		fflush(stdout);
		_exit(0);
	}
	if (child < 0 || waitpid(child, &status, 0) != child || !WIFEXITED(status)) {
		printf("  FAILED: a start of the gateway crashed\n");
		W->failed++;
	}
	*failed = W->failed;
	W->cut = 0;
	return WIFEXITED(status) && WEXITSTATUS(status) == POWER_GONE;
}

void w_new(void)
{
	if (W == NULL) {
		W = mmap(NULL, sizeof(*W), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1,
			 0);
		if (W == MAP_FAILED) {
			perror("mmap");
			exit(1);
		}
	}
	memset(W, 0, sizeof(*W));
	W->random = 1;
	W->nodes = W_NODES;
	for (int n = 0; n < W_MOST; n++) {
		memset(W->node[n].eui64, 0x10 + n, 8);
		memset(W->node[n].pub, 0xA0 + n, 64);
		W->node[n].seals = NET_CONFIG_KEY_NONE;
	}
}

/* ---- Time -------------------------------------------------------------- */

void w_late(int n)
{
	w_node_t *d = &W->node[n];
	int count = d->answers;

	d->answers = 0;
	for (int i = 0; i < count; i++) {
		(void)join_update_on_uplink(d->eui64, (const uint8_t *)&d->answer[i],
					    sizeof(d->answer[i]));
	}
}

void w_secs(int s)
{
	for (; s > 0; s -= 5) {
		stub_tick(5);
		stub_bus();
		join_update_tick();
		join_removed_tick();
		for (int n = 0; n < W->nodes; n++) {
			if (!W->node[n].mute) {
				w_late(n);
			}
		}
		stub_cloud();
		stub_bus();
		truth();
		for (int n = 0; n < W->nodes; n++) {
			join_registry_entry_t e;

			if (join_registry_find(W->node[n].eui64, &e) && !W->node[n].deaf &&
			    !W->node[n].mute && !w_in(n) && !w_hears(&W->node[n])) {
				W->lost++;
			}
		}
	}
}

int w_join(int n)
{
	w_node_t *d = &W->node[n];
	struct onrp_jrc_node jn = {.hw_model = 64};
	struct onrp_cojp_resp resp = {0};
	struct onrp_oscore osc = {.sender_id_len = 1, .recipient_id_len = 1};

	jn.osc = &osc;
	memcpy(jn.eui64, d->eui64, 8);
	memcpy(jn.x, d->pub, 32);
	memcpy(jn.y, &d->pub[32], 32);
	join_admit(NULL, &jn, &resp);
	if (resp.status == ONRP_COJP_OK) {
		memset(d->has, 0, sizeof(d->has)); /* a new join: nothing from before */
		d->id = resp.long_rd_id;
		d->seals = resp.key_index;
		d->has[resp.key_index] = true;
		memcpy(d->pair[resp.key_index], resp.mac_cipher_key, 16);
		memcpy(&d->pair[resp.key_index][16], resp.mac_integrity_key, 16);
		d->ssn = 0;
		d->answers = 0;
		if (w_in_join != NULL) {
			w_in_join();
		}
		join_update_on_joined(NULL, &jn, &osc);
		truth();
	}
	stub_bus();
	return resp.status;
}

void w_record(int n, uint8_t hold)
{
	static item_t it;
	const w_node_t *d = &W->node[n];
	struct onrp_oscore o = {.sender_id_len = 1, .recipient_id_len = 1, .ssn = d->ssn};
	struct onrp_member_state st = {hold, d->seals, 0};

	memset(&it, 0, sizeof(it));
	memcpy(it.eui64, d->eui64, 8);
	it.record.long_rd_id = d->id;
	it.record.hw_model = 64;
	memcpy(it.record.public_key, d->pub, 64);
	it.record.rec_len = (uint8_t)onrp_member_record_export(&o, &st, it.record.rec,
							       sizeof(it.record.rec));
	join_import(&it);
	truth();
}
