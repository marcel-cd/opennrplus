// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_admit.c with join_joined.c: a node hears "ok"
 * only with its registry entry and the record of its join stored; a store
 * without room refuses it, uses up no window and leaves what was there. */

#include <string.h>

#include "check.h"

#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_log.h"
#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_report.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_fleet/slip_fleet.h"
#include "time_sync/time_sync.h"

/* ---- The world around the tested files --------------------------------- */

static struct {
	bool registry_full, records_full; /* the store's answers */
	bool there;                       /* the node is registered */
	join_registry_entry_t e;
	struct onrp_oscore rec; /* the record of its join, ssn 0: none */
	struct onrp_member_state st;
	unsigned int pairs, replaced; /* pairs of keys so far; since the decision */
	bool removed;                 /* at this gateway */
	bool window;            /* the Local one */
	unsigned int refused, admitted, rejoined, reported;
	int why;
} w;

bool join_registry_find(const uint8_t eui64[8], join_registry_entry_t *out)
{
	*out = w.e;
	return w.there;
}

esp_err_t join_registry_add(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			    uint16_t hw_model, join_how_t how, uint32_t long_rd_id,
			    join_registry_entry_t *out)
{
	if (w.registry_full) {
		return ESP_ERR_NO_MEM;
	}
	memset(&w.e, 0, sizeof(w.e));
	memcpy(w.e.eui64, eui64, 8);
	w.e.long_rd_id = 0x0101;
	w.there = true;
	w.removed = false;
	*out = w.e;
	return ESP_OK;
}

esp_err_t join_registry_remove(const uint8_t eui64[8])
{
	w.there = false;
	return ESP_OK;
}

esp_err_t join_registry_set_hw_model(const uint8_t eui64[8], uint16_t hw_model)
{
	return ESP_OK;
}

esp_err_t join_osc_put(uint32_t long_rd_id, const struct onrp_oscore *o,
		       const struct onrp_member_state *st)
{
	if (w.records_full) {
		return ESP_ERR_NO_MEM;
	}
	w.rec = *o;
	w.st = *st;
	return ESP_OK;
}

uint32_t join_window_left_how(join_how_t how)
{
	return how == JOIN_HOW_LOCAL && w.window ? 60U : 0U;
}

bool join_window_is_open(void)
{
	return w.window;
}

bool join_window_take(void)
{
	bool was = w.window;

	w.window = false;
	return was;
}

void join_log_add(join_log_event_t what, const uint8_t eui64[8], int32_t arg)
{
	w.refused += what == JOIN_LOG_REFUSED ? 1U : 0U;
	w.admitted += what == JOIN_LOG_ADMITTED ? 1U : 0U;
	w.rejoined += what == JOIN_LOG_REJOINED ? 1U : 0U;
	w.why = what == JOIN_LOG_REFUSED ? (int)arg : w.why;
}

const char *join_log_why_str(int why)
{
	return "why";
}

bool join_report_node(join_report_change_t change, const join_registry_entry_t *e)
{
	w.reported++;
	return true;
}

void join_report_pending(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			 uint16_t hw_model)
{
}

bool net_config_net_get(net_config_net_t *out)
{
	memset(out, 0, sizeof(*out));
	return true;
}

bool net_config_join_get(net_config_join_t *out)
{
	memset(out, 0, sizeof(*out));
	return false;
}

bool net_config_keys_all(net_config_net_t *net, net_config_keys_t *keys, unsigned int *pairs)
{
	memset(net, 0, sizeof(*net));
	memset(keys, 0, sizeof(*keys));
	*pairs = w.pairs;
	return true;
}

unsigned int net_config_pairs(void)
{
	return w.pairs + w.replaced;
}

void join_osc_lock(void) {}
void join_osc_unlock(void) {}

bool join_removed_has(const uint8_t eui64[8])
{
	return w.removed;
}

esp_err_t join_removed_add(const uint8_t eui64[8], uint32_t long_rd_id)
{
	w.removed = true;
	return ESP_OK;
}

void net_config_cfg(struct onrp_mac_cfg *out)
{
	memset(out, 0, sizeof(*out));
}

bool device_roster_decision(const uint8_t eui64[8], device_roster_decision_t *out)
{
	return false;
}

bool join_need_roster_id(const uint8_t eui64[8], uint32_t *long_rd_id)
{
	return false;
}

bool join_need_member_joins(const uint8_t eui64[8], uint32_t long_rd_id)
{
	return false;
}

void join_need_done(const uint8_t eui64[8]) {}
void join_update_drop(const uint8_t eui64[8]) {}
void join_update_kick_later(void) {}

esp_err_t slip_fleet_send_hw_model(const uint8_t eui64[8], uint8_t hw_model, uint32_t long_rd_id)
{
	return ESP_OK;
}

bool time_sync_is_synced(void)
{
	return false;
}

int onrp_edhoc_fingerprint(const uint8_t x[32], const uint8_t y[32], uint8_t fp[16])
{
	memset(fp, 0, 16);
	return 0;
}

/* ---- The test ---------------------------------------------------------- */

/* One join as the join library runs it: admit(), and joined() after an
 * ok. ssn tells the join's context from another one's. */
static enum onrp_cojp_status join(uint64_t ssn)
{
	struct onrp_oscore osc = {.ssn = ssn};
	const struct onrp_jrc_node node = {.eui64 = {1, 2, 3}, .osc = &osc};
	struct onrp_cojp_resp resp = {.status = ONRP_COJP_BLOCKED};

	w.reported = 0;
	join_admit(NULL, &node, &resp);
	if (resp.status == ONRP_COJP_OK) {
		join_update_on_joined(NULL, &node, &osc);
	}
	return resp.status;
}

int main(void)
{
	CASE("room for it: ok, its record stored, the window used up, reported");
	w.window = true;
	CHECK(join(7) == ONRP_COJP_OK);
	CHECK(w.there && w.rec.ssn == 7 && !w.window && w.admitted == 1 && w.reported == 2);

	CASE("again: ok, the record of the new join");
	CHECK(join(8) == ONRP_COJP_OK);
	CHECK(w.rec.ssn == 8 && w.rejoined == 1 && w.reported == 2);

	CASE("again, its record not stored: refused, registered with its old record");
	w.records_full = true;
	CHECK(join(9) == ONRP_COJP_BLOCKED);
	CHECK(w.there && w.rec.ssn == 8 && w.rejoined == 1 && w.reported == 0);
	CHECK(w.refused == 1 && w.why == JOIN_WHY_FULL);

	CASE("a new node, its record not stored: refused, not registered, the window open");
	memset(&w, 0, sizeof(w));
	w.window = true;
	w.records_full = true;
	CHECK(join(7) == ONRP_COJP_BLOCKED);
	CHECK(!w.there && w.window && w.admitted == 0 && w.reported == 0);
	CHECK(w.refused == 1 && w.why == JOIN_WHY_FULL);

	CASE("a new node, the registry full: the same");
	w.registry_full = true;
	CHECK(join(7) == ONRP_COJP_BLOCKED);
	CHECK(!w.there && w.window && w.refused == 2 && w.why == JOIN_WHY_FULL);

	CASE("room again: the window that stayed open takes it");
	w.registry_full = false;
	w.records_full = false;
	CHECK(join(7) == ONRP_COJP_OK);
	CHECK(w.there && !w.window && w.admitted == 1);

	CASE("another new node, the window used up: refused as before");
	w.there = false;
	CHECK(join(7) == ONRP_COJP_UNKNOWN);
	CHECK(!w.there && w.why == JOIN_WHY_CLOSED);

	CASE("its pair replaced while it joined: in, but it holds no pair");
	w.window = true;
	w.replaced = 1;
	CHECK(join(7) == ONRP_COJP_OK);
	CHECK(w.there && w.st.hold == ONRP_MEMBER_NONE);

	CASE("a node removed here: refused; joining open, no room: refused, still removed");
	memset(&w, 0, sizeof(w));
	w.removed = true;
	CHECK(join(7) == ONRP_COJP_UNKNOWN && w.why == JOIN_WHY_REMOVED);
	w.window = true;
	w.records_full = true;
	CHECK(join(7) == ONRP_COJP_BLOCKED && w.why == JOIN_WHY_FULL);
	CHECK(!w.there && w.removed && w.window);

	CASE("a node removed here, joining open: in, removed no more");
	w.records_full = false;
	CHECK(join(7) == ONRP_COJP_OK);
	CHECK(w.there && !w.removed && !w.window);

	return t_result("t_admit");
}
