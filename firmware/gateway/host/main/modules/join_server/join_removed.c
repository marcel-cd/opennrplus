// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The nodes removed at this gateway that its cloud does not know of yet
 * (doc/architecture.org J2). The cloud's roster and its join records say
 * "a member of the network" until the cloud took the removal: with the
 * cloud away, a node removed on the page would come back by the roster as
 * soon as it asks. So their EUI-64s are kept in the flash (NVS "join",
 * key "removed"; join_removed_list.h), and as long as one is there:
 *   - it is refused at the join (join_admit.c), a join record of it is
 *     not taken (join_import.c) nor asked for (join_need.c);
 *   - the removal is reported at every session with the cloud, and again
 *     while the roster still lists it. At a follower that report is also
 *     what makes the network's owner change the keys (K2).
 * It goes when the cloud's roster lists it no more — what the operator
 * decides about the node from then on counts again — or when a person
 * lets it in at this gateway (the Local window), or with the network
 * (join_forget.c). It stays when the gateway lets go of its cloud, and one
 * without a cloud keeps it too: the cloud it is added to next may be the
 * one from before. That one has seen none of it, though, so nothing hangs
 * on it there: a full list lets go of one, a write that fails is no reason
 * to keep a node.
 *
 * Written before the node leaves the registry: when the power goes in
 * between, the next start finds it in both and removes it for good.
 * Reports go from the join task alone, like the admissions: the cloud
 * gets them in the order in which they happened.
 */

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include "cloud/identity.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_removed_list.h"
#include "join_report.h"
#include "modules/device_roster/device_roster.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "join_removed";

#define NS      "join"
#define KEY     "removed"
#define LOOK_MS 10000U /* while one is in the list and the cloud is there */

static nvs_handle_t s_nvs;
static SemaphoreHandle_t s_mu; /* a change with its write, one after the other */
static StaticSemaphore_t s_mu_mem;
static portMUX_TYPE s_ram = portMUX_INITIALIZER_UNLOCKED; /* s_l, for the quick reads */
static join_removed_list_t s_l;
static atomic_bool s_session; /* a new session with the cloud */

static uint32_t now_s(void)
{
	return (uint32_t)(esp_timer_get_time() / 1000000);
}

/* Under s_mu: the list as it is into the flash. */
static esp_err_t write_down(void)
{
	static uint8_t blob[JOIN_REMOVED_BLOB_MAX];
	size_t len = join_removed_list_store(&s_l, blob);
	esp_err_t err = s_l.count > 0U ? nvs_set_blob(s_nvs, KEY, blob, len)
				       : nvs_erase_key(s_nvs, KEY);

	if (s_l.count == 0U && err == ESP_ERR_NVS_NOT_FOUND) {
		return ESP_OK;
	}
	return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

/* Under s_mu: out of the list; false: it was not there. A write that
 * fails is made up for with the next one: after a restart the node is in
 * the list again, and the cloud is told again or the registry has it
 * (join_removed_init()). */
static bool drop(const uint8_t eui64[8])
{
	taskENTER_CRITICAL(&s_ram);
	bool was = join_removed_list_drop(&s_l, eui64);

	taskEXIT_CRITICAL(&s_ram);
	if (was) {
		esp_err_t err = write_down();

		if (err != ESP_OK) {
			ESP_LOGW(TAG, "the list of removed nodes is not stored: %s",
				 esp_err_to_name(err));
		}
	}
	return was;
}

esp_err_t join_removed_add(const uint8_t eui64[8], uint32_t long_rd_id)
{
	esp_err_t err = ESP_ERR_NO_MEM;
	bool cloud = identity_is_enrolled();

	xSemaphoreTake(s_mu, portMAX_DELAY);
	taskENTER_CRITICAL(&s_ram);
	bool had = join_removed_list_find(&s_l, eui64) != NULL;

	if (!cloud && !had && s_l.count == JOIN_REMOVED_MAX) {
		uint8_t first[8];

		memcpy(first, s_l.n[0].eui64, sizeof(first));
		(void)join_removed_list_drop(&s_l, first);
	}
	bool in = join_removed_list_add(&s_l, eui64, long_rd_id);

	taskEXIT_CRITICAL(&s_ram);
	if (in) {
		err = write_down();
	}
	if (cloud && in && !had && err != ESP_OK) {
		taskENTER_CRITICAL(&s_ram);
		(void)join_removed_list_drop(&s_l, eui64);
		taskEXIT_CRITICAL(&s_ram);
	}
	xSemaphoreGive(s_mu);
	return cloud ? err : ESP_OK;
}

bool join_removed_has(const uint8_t eui64[8])
{
	taskENTER_CRITICAL(&s_ram);
	bool has = join_removed_list_find(&s_l, eui64) != NULL;

	taskEXIT_CRITICAL(&s_ram);
	return has;
}

void join_removed_let_in(const uint8_t eui64[8])
{
	char eui[17];

	xSemaphoreTake(s_mu, portMAX_DELAY);
	bool was = drop(eui64);

	xSemaphoreGive(s_mu);
	if (was) {
		join_eui64_str(eui64, eui);
		ESP_LOGI(TAG, "%s, removed before, is a member again", eui);
	}
}

void join_removed_clear(void)
{
	xSemaphoreTake(s_mu, portMAX_DELAY);
	taskENTER_CRITICAL(&s_ram);
	bool any = s_l.count > 0U;

	memset(&s_l, 0, sizeof(s_l));
	taskEXIT_CRITICAL(&s_ram);
	if (any) {
		(void)write_down();
	}
	xSemaphoreGive(s_mu);
}

void join_removed_connected(void)
{
	atomic_store(&s_session, true);
	join_server_post(JOIN_ITEM_WAKE);
}

uint32_t join_removed_wait_ms(void)
{
	return s_l.count > 0U && mqtt_is_connected() ? LOOK_MS : 0U;
}

/* The i-th node; false: there are not so many. */
static bool at(unsigned int i, join_removed_node_t *out)
{
	taskENTER_CRITICAL(&s_ram);
	bool has = i < s_l.count;

	if (has) {
		*out = s_l.n[i];
	}
	taskEXIT_CRITICAL(&s_ram);
	return has;
}

/* The cloud would still let it in: joined, or a decision on it that lets
 * it join (Known, approved). A blocked one it keeps out itself. */
static bool cloud_lists(const uint8_t eui64[8])
{
	device_roster_decision_t d;

	return device_roster_joined(eui64) ||
	       (device_roster_decision(eui64, &d) && d.state != DEVICE_ROSTER_BLOCKED);
}

/* Under s_mu: what is due for one node. */
static void look(join_removed_node_t *n)
{
	join_registry_entry_t e = {.long_rd_id = n->long_rd_id};
	char eui[17];

	join_eui64_str(n->eui64, eui);
	memcpy(e.eui64, n->eui64, 8);
	switch (join_removed_list_due(n, cloud_lists(n->eui64), now_s())) {
	case JOIN_REMOVED_TELL:
		if (!join_report_node(JOIN_REPORT_REMOVED, &e)) {
			return; /* the queue is full: at the next look */
		}
		join_removed_list_told(n, now_s());
		ESP_LOGI(TAG, "%s: the cloud is told that it was removed here", eui);
		break;
	case JOIN_REMOVED_GO:
		ESP_LOGI(TAG, "%s: the cloud took its removal", eui);
		(void)drop(n->eui64);
		return;
	default:
		break;
	}
	taskENTER_CRITICAL(&s_ram);
	join_removed_node_t *in = join_removed_list_find(&s_l, n->eui64);

	if (in != NULL) {
		*in = *n;
	}
	taskEXIT_CRITICAL(&s_ram);
}

void join_removed_tick(void)
{
	join_removed_node_t n;

	if (!mqtt_is_connected()) {
		return;
	}
	xSemaphoreTake(s_mu, portMAX_DELAY);
	if (atomic_exchange(&s_session, false)) {
		taskENTER_CRITICAL(&s_ram);
		join_removed_list_session(&s_l);
		taskEXIT_CRITICAL(&s_ram);
	}
	/* From the end: one that goes gives its place to the last. */
	for (unsigned int i = s_l.count; i-- > 0U;) {
		if (at(i, &n)) {
			look(&n);
		}
	}
	xSemaphoreGive(s_mu);
}

void join_removed_iter(void (*visit)(const uint8_t eui64[8], uint32_t long_rd_id, void *user),
		       void *user)
{
	join_removed_node_t n;

	for (unsigned int i = 0; at(i, &n); i++) {
		visit(n.eui64, n.long_rd_id, user);
	}
}

void join_removed_check(void)
{
	join_removed_node_t n;
	join_registry_entry_t e;

	for (unsigned int i = s_l.count; i-- > 0U;) {
		if (!at(i, &n) || !join_registry_find(n.eui64, &e)) {
			continue;
		}
		if (e.long_rd_id == n.long_rd_id) {
			(void)join_remove(n.eui64, JOIN_REMOVED_HERE); /* the power went */
		} else {
			join_removed_let_in(n.eui64); /* admitted anew, with another ID */
		}
	}
}

esp_err_t join_removed_init(void)
{
	static uint8_t blob[JOIN_REMOVED_BLOB_MAX];
	size_t len = sizeof(blob);

	s_mu = xSemaphoreCreateMutexStatic(&s_mu_mem);

	esp_err_t err = nvs_open(NS, NVS_READWRITE, &s_nvs);

	if (err != ESP_OK) {
		return err;
	}
	err = nvs_get_blob(s_nvs, KEY, blob, &len);
	if (err == ESP_OK && !join_removed_list_load(&s_l, blob, len)) {
		ESP_LOGE(TAG, "the list of removed nodes cannot be read: a node removed while "
			      "the cloud was away may come back, remove it again");
	}
	join_removed_check();
	if (s_l.count > 0U) {
		ESP_LOGW(TAG, "%u node(s) removed here, the cloud is told", s_l.count);
	}
	return ESP_OK;
}
