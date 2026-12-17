// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * device_roster — see device_roster.h. The joined part: a packed table
 * in RAM that is also the NVS blob (CFG_DEVICE_ROSTER, device_roster_priv.h).
 * A push is decoded into a scratch table, diffed against the cache for
 * the radio's fleet (slip_fleet must learn a new node's Long RD ID
 * before the node uses it), then copied over the cache and stored. The
 * decided-on part: device_roster_decided.c.
 *
 * CLOUD_EVENT_FORGOTTEN: the roster was that cloud's — both parts go,
 * and the radio's fleet table with them.
 */

#include "device_roster.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "config/config_keys.h"
#include "device_roster_priv.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "device_roster";

#define ROSTER_TOPIC "devices/roster" /* below tb/<gw>/ */

static struct roster_blob s_cache;
static _Atomic uint16_t s_count;
/* A push decoded, before it replaces the cache: 6.5 KB, not on the MQTT
 * task's stack. */
static struct roster_blob s_next;
static struct roster_decided_list s_next_dec;
static bool s_subscribed;
static device_roster_change_fn s_change_cb;

static esp_err_t store(void)
{
	return config_set_blob(CFG_DEVICE_ROSTER, &s_cache,
			       sizeof(s_cache.hdr) + (size_t)s_cache.hdr.count * sizeof(s_cache.entries[0]));
}

static void load(void)
{
	size_t len = 0;

	if (config_get_blob(CFG_DEVICE_ROSTER, &s_cache, sizeof(s_cache), &len) != ESP_OK ||
	    len < sizeof(s_cache.hdr) || s_cache.hdr.magic != ROSTER_MAGIC ||
	    s_cache.hdr.version != ROSTER_VERSION) {
		/* none, or another layout: the next push fills it (and an old
		 * generated_at must not make that push look stale) */
		memset(&s_cache, 0, sizeof(s_cache));
	}
	if (s_cache.hdr.count > DEVICE_ROSTER_MAX_ENTRIES) {
		s_cache.hdr.count = DEVICE_ROSTER_MAX_ENTRIES;
	}
	atomic_store(&s_count, s_cache.hdr.count);
	ESP_LOGI(TAG, "%u joined node(s) from NVS", (unsigned int)s_cache.hdr.count);
}

static const struct roster_entry *find(const struct roster_blob *b, uint16_t n,
				       const uint8_t eui64[8])
{
	for (uint16_t i = 0; i < n; i++) {
		if (memcmp(b->entries[i].eui64, eui64, 8) == 0) {
			return &b->entries[i];
		}
	}
	return NULL;
}

/* Each joined node the push adds, changes or drops, to the listener.
 * O(n²) over ≤ 500 entries: a few ms, only on a push. */
static void diff(const struct roster_blob *next)
{
	device_roster_change_fn cb = s_change_cb;
	uint16_t old_n = atomic_load(&s_count);
	unsigned int changed = 0, removed = 0;

	if (cb == NULL) {
		return;
	}
	for (uint16_t i = 0; i < next->hdr.count; i++) {
		const struct roster_entry *e = &next->entries[i];
		const struct roster_entry *o = find(&s_cache, old_n, e->eui64);

		if (o == NULL || o->hw_model != e->hw_model || o->long_rd_id != e->long_rd_id) {
			cb(e->eui64, e->hw_model, e->long_rd_id, false);
			changed++;
		}
	}
	for (uint16_t i = 0; i < old_n; i++) {
		const struct roster_entry *o = &s_cache.entries[i];

		if (find(next, next->hdr.count, o->eui64) == NULL) {
			cb(o->eui64, o->hw_model, o->long_rd_id, true);
			removed++;
		}
	}
	if (changed != 0U || removed != 0U) {
		ESP_LOGI(TAG, "joined nodes: %u added or changed, %u removed", changed, removed);
	}
}

static void apply(const uint8_t *body, size_t len)
{
	if (!roster_decode(body, len, &s_next, &s_next_dec)) {
		return;
	}
	/* "<": a replay of the same roster installs again (a restored cloud) */
	if (s_next.hdr.generated_at_unix_s != 0U &&
	    s_next.hdr.generated_at_unix_s < s_cache.hdr.generated_at_unix_s) {
		ESP_LOGW(TAG, "roster of %llu older than the one of %llu: ignored",
			 (unsigned long long)s_next.hdr.generated_at_unix_s,
			 (unsigned long long)s_cache.hdr.generated_at_unix_s);
		return;
	}
	diff(&s_next);
	memcpy(&s_cache, &s_next, sizeof(s_next));
	atomic_store(&s_count, s_next.hdr.count);
	esp_err_t err = store();

	if (err != ESP_OK) {
		ESP_LOGW(TAG, "not stored: %s (the RAM copy holds)", esp_err_to_name(err));
	}
	bool dec_changed = roster_decided_set(&s_next_dec);

	ESP_LOGI(TAG, "roster: %u joined, %u decided on%s", (unsigned int)s_next.hdr.count,
		 (unsigned int)s_next_dec.count, dec_changed ? " (changed)" : "");
	tyBusPublish(ROSTER_EVENT_CHANGED, NULL, 0);
}

/* The gateway's cloud is forgotten: its nodes are no longer this
 * gateway's. An empty roster takes the place of the stored one — the
 * change listener takes every node out of the radio's fleet table — and
 * both parts leave RAM and NVS; the next cloud's roster is the first
 * (no generated_at to be older than). mqtt.c dropped its client on the
 * same event before (app.c: it follows first), so no push runs
 * meanwhile. No ROSTER_EVENT_CHANGED: the join server clears its own
 * part on the event that brought this. */
static void on_forgotten(const TyBusEvent *e)
{
	unsigned int n = atomic_load(&s_count);

	(void)e;
	memset(&s_next, 0, sizeof(s_next));
	memset(&s_next_dec, 0, sizeof(s_next_dec));
	diff(&s_next);
	atomic_store(&s_count, 0);
	memset(&s_cache, 0, sizeof(s_cache));
	(void)config_erase(CFG_DEVICE_ROSTER);
	roster_decided_clear();
	ESP_LOGW(TAG, "the cloud is forgotten: its roster of %u joined node(s) is erased", n);
}

bool device_roster_joined(const uint8_t eui64[8])
{
	return find(&s_cache, atomic_load(&s_count), eui64) != NULL;
}

void device_roster_iter(device_roster_visit_fn visitor, void *user)
{
	uint16_t n = atomic_load(&s_count);

	for (uint16_t i = 0; visitor != NULL && i < n; i++) {
		const struct roster_entry *e = &s_cache.entries[i];

		if (!visitor(e->eui64, e->hw_model, e->long_rd_id, user)) {
			return;
		}
	}
}

void device_roster_set_change_cb(device_roster_change_fn cb)
{
	s_change_cb = cb;
}

static void on_roster(const char *topic, size_t topic_len, const void *data, size_t data_len,
		      void *user)
{
	(void)topic;
	(void)topic_len;
	(void)user;
	apply(data, data_len);
}

static void subscribe(void)
{
	/* mqtt fills in tb/<serial>/ on every connect: a new serial needs
	 * nothing here */
	if (!s_subscribed && mqtt_subscribe_tb(ROSTER_TOPIC, 1, on_roster, NULL) == ESP_OK) {
		s_subscribed = true;
	}
}

static void on_enrolled(const TyBusEvent *e)
{
	(void)e;
	subscribe();
}

static const TyBusStateTableRow kTable[] = {
	{NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false},
	{NULL, CLOUD_EVENT_FORGOTTEN, NULL, on_forgotten, NULL, NULL, false},
};

static TyBusSubscriber s_sub =
	TB_SUBSCRIBER("device_roster", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t device_roster_init(void)
{
	load();
	roster_decided_init();
	tyBusSubscribe(&s_sub);
	if (identity_is_enrolled()) {
		subscribe();
	}
	return ESP_OK;
}
