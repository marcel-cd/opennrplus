// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC configuration as protobuf (<onrp/mac/config_pb.h>, rule C2):
 * nanopb's MacConfig to and from struct onrp_mac_cfg, by
 * one list of the fields — group and field the same in both — and the
 * airtime settings by profile number; the safe ranges (cfg_ranges.h) and
 * the code tables' values (TS 103 636-4) for the settings report.
 */

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <string.h>

#include <pb_decode.h>
#include <pb_encode.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/codes.h>
#include <onrp/mac/config_pb.h>

#include "airtime_priv.h"
#include "cfg_ranges.h"

/* Every numeric field, X(group, field); radio.tx_power_dbm (signed) and
 * mesh.cost (an enum) apart. */
#define FIELDS(X)                                                                                  \
	X(beacon, cluster_period_ms) X(beacon, network_period_ms) X(beacon, count_to_trigger)      \
	X(beacon, rel_quality_db) X(beacon, min_quality_db) X(beacon, network_channel)             \
	X(rach, every_frames) X(rach, cw_min_sig) X(rach, cw_max_sig)                              \
	X(assoc, max_children) X(assoc, reject_time_s)                                             \
	X(mesh, routers_per_parent) X(mesh, router_max_cost) X(mesh, router_idle_s)                \
	X(mesh, orphan_hold_s) X(mesh, search_pause_max_s) X(mesh, scan_interval_s)                \
	X(mesh, move_gain) X(mesh, move_after_s) X(mesh, source_routing) X(mesh, sr_validity_s)    \
	X(mesh, channel_lead_s)                                                                    \
	X(join, max_pledges) X(join, pledge_time_s) X(join, window_s) X(join, session_s)           \
	X(join, retry_after_s) X(join, reply_s) X(join, attempts) X(join, search_s)                \
	X(rekey, retry_s) X(rekey, switch_s) X(rekey, grace_s)                                     \
	X(keepalive, ul_period_s) X(keepalive, forget_after)                                       \
	X(radio, channel) X(harq, max_retx) X(t2, guard_us) X(t2, fallback_after)                  \
	X(loss, max_missed) X(loss, unanswered_after)

/* The fields with a TS 103 636-4 code table: X(Message, group, field,
 * table, least): the table's values from `least` on are taken (the beacon
 * periods: cfg_ranges.h; the others: all). */
#define CODED(X)                                                                                   \
	X(Beacon, beacon, cluster_period_ms, ONRP_MAC_CODE_CB_PERIOD_MS, ONRP_CFG_CB_PERIOD_MIN_MS) \
	X(Beacon, beacon, network_period_ms, ONRP_MAC_CODE_NB_PERIOD_MS, ONRP_CFG_NB_PERIOD_MIN_MS) \
	X(Beacon, beacon, count_to_trigger, ONRP_MAC_CODE_COUNT_TO_TRIGGER, 0)                     \
	X(Beacon, beacon, rel_quality_db, ONRP_MAC_CODE_QUALITY_DB, 0)                             \
	X(Beacon, beacon, min_quality_db, ONRP_MAC_CODE_QUALITY_DB, 0)                             \
	X(Assoc, assoc, reject_time_s, ONRP_MAC_CODE_REJECT_TIMER_S, 0)                            \
	X(Keepalive, keepalive, ul_period_s, ONRP_MAC_CODE_UL_PERIOD_S, 0)                         \
	X(Mesh, mesh, sr_validity_s, ONRP_MAC_CODE_SR_VALIDITY_S, 0)

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* The lowest and highest value of a code table that is taken. */
static void code_span(uint8_t table, int32_t least, int32_t *lo, int32_t *hi)
{
	int32_t v;
	bool any = false;

	for (unsigned int code = 0; code < 64U; code++) {
		if (onrp_mac_code_value((enum onrp_mac_code)table, (uint8_t)code, &v) != 0 ||
		    v < least) {
			continue;
		}
		*lo = any && *lo < v ? *lo : v;
		*hi = any && *hi > v ? *hi : v;
		any = true;
	}
}

/* The largest value a field of the struct holds. */
#define UMAX(x) ((uint32_t)(sizeof(x) == 1U ? UINT8_MAX : sizeof(x) == 2U ? UINT16_MAX : UINT32_MAX))

/* proto enum AirtimeField <-> enum onrp_airtime_field. */
static uint8_t field_of(onrp_cfg_AirtimeField f)
{
	return f == onrp_cfg_AirtimeField_AIRTIME_REPETITION      ? ONRP_AIRTIME_REPETITION
	       : f == onrp_cfg_AirtimeField_AIRTIME_LISTEN_EVERY  ? ONRP_AIRTIME_LISTEN_EVERY
	       : f == onrp_cfg_AirtimeField_AIRTIME_ALWAYS_LISTEN ? ONRP_AIRTIME_ALWAYS_LISTEN
								  : 0U;
}

static onrp_cfg_AirtimeField pb_field(uint8_t f)
{
	return f == ONRP_AIRTIME_REPETITION      ? onrp_cfg_AirtimeField_AIRTIME_REPETITION
	       : f == ONRP_AIRTIME_LISTEN_EVERY  ? onrp_cfg_AirtimeField_AIRTIME_LISTEN_EVERY
	       : f == ONRP_AIRTIME_ALWAYS_LISTEN ? onrp_cfg_AirtimeField_AIRTIME_ALWAYS_LISTEN
						 : onrp_cfg_AirtimeField_AIRTIME_NONE;
}

int onrp_mac_cfg_from_pb(struct onrp_mac_cfg *c, const onrp_cfg_MacConfig *m)
{
	struct onrp_mac_cfg n;
	int skipped = 0;

	if (c == NULL || m == NULL) {
		return -EINVAL;
	}
	n = *c;
	if (m->has_version) {
		n.version = m->version;
	}
#define FROM(g, f)                                                                                 \
	if (m->has_##g && m->g.has_##f) {                                                          \
		if (m->g.f > UMAX(n.g.f)) {                                                        \
			return -ERANGE;                                                            \
		}                                                                                  \
		n.g.f = (__typeof__(n.g.f))m->g.f;                                                 \
	}
	FIELDS(FROM)
#undef FROM
	/* Field 10 was a hop limit, 1 to 15: a host or a cloud of an earlier
	 * version still sends one, and each of them means on (D1). */
	n.mesh.source_routing = n.mesh.source_routing > 1U ? 1U : n.mesh.source_routing;
	if (m->has_radio && m->radio.has_tx_power_dbm) {
		if (m->radio.tx_power_dbm < INT8_MIN || m->radio.tx_power_dbm > INT8_MAX) {
			return -ERANGE;
		}
		n.radio.tx_power_dbm = (int8_t)m->radio.tx_power_dbm;
	}
	if (m->has_mesh && m->mesh.has_cost) {
		n.mesh.cost = m->mesh.cost == onrp_cfg_Cost_COST_HOPS ? ONRP_MAC_COST_HOPS
								      : ONRP_MAC_COST_QUALITY;
	}
	for (pb_size_t i = 0; i < m->airtime_count; i++) {
		const onrp_cfg_Airtime *a = &m->airtime[i];
		const struct onrp_airtime_profile *p =
			a->profile <= UINT8_MAX ? onrp_airtime_profile_by_id((uint8_t)a->profile) : NULL;
		uint8_t f = field_of(a->field);
		int err;

		if (p == NULL || (p->tunable & f) == 0U) {
			skipped++; /* another firmware's profile or a newer field */
			continue;
		}
		err = mac_cfg_airtime_set(&n, p->id, f, a->value);
		if (err) {
			return err;
		}
	}
	*c = n;
	return skipped;
}

/* One field into m: the group and the field present. */
#define SET(m, g, f, v)                                                                            \
	do {                                                                                       \
		(m)->has_##g = true;                                                               \
		(m)->g.has_##f = true;                                                             \
		(m)->g.f = (v);                                                                    \
	} while (0)

/* Every tunable field of every registered profile as c sets it, or only
 * those in which it differs from base. */
static void airtime_pb(onrp_cfg_MacConfig *m, const struct onrp_mac_cfg *c,
		       const struct onrp_mac_cfg *base)
{
	const struct onrp_airtime_profile *p;

	for (unsigned int k = 0; (p = onrp_airtime_profile_at(k)) != NULL; k++) {
		struct onrp_airtime_link l, b;

		onrp_mac_cfg_airtime_link(c, p, &l);
		onrp_mac_cfg_airtime_link(base, p, &b);
		for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
			int32_t v = mac_airtime_field_value(&l, i);

			if ((p->tunable & (1U << i)) == 0U || m->airtime_count >= COUNT(m->airtime) ||
			    (base != NULL && v == mac_airtime_field_value(&b, i))) {
				continue;
			}
			m->airtime[m->airtime_count++] = (onrp_cfg_Airtime){
				.profile = p->id,
				.field = pb_field((uint8_t)(1U << i)),
				.value = v,
			};
		}
	}
}

void onrp_mac_cfg_diff_pb(const struct onrp_mac_cfg *c, const struct onrp_mac_cfg *base,
			  onrp_cfg_MacConfig *m)
{
	*m = (onrp_cfg_MacConfig)onrp_cfg_MacConfig_init_zero;
	if (base == NULL || c->version != base->version) {
		m->has_version = true;
		m->version = c->version;
	}
#define DIFF(g, f)                                                                                 \
	if (base == NULL || c->g.f != base->g.f) {                                                 \
		SET(m, g, f, c->g.f);                                                              \
	}
	FIELDS(DIFF)
#undef DIFF
	if (base == NULL || c->radio.tx_power_dbm != base->radio.tx_power_dbm) {
		SET(m, radio, tx_power_dbm, c->radio.tx_power_dbm);
	}
	if (base == NULL || c->mesh.cost != base->mesh.cost) {
		SET(m, mesh, cost,
		    c->mesh.cost == ONRP_MAC_COST_HOPS ? onrp_cfg_Cost_COST_HOPS
						       : onrp_cfg_Cost_COST_QUALITY);
	}
	airtime_pb(m, c, base);
}

void onrp_mac_cfg_to_pb(const struct onrp_mac_cfg *c, onrp_cfg_MacConfig *m)
{
	onrp_mac_cfg_diff_pb(c, NULL, m);
}

unsigned int onrp_mac_cfg_pb_absent(const onrp_cfg_MacConfig *m, const char **first)
{
	const char *one = NULL;
	unsigned int n = 0;

#define ABSENT(g, f)                                                                               \
	if (!(m->has_##g && m->g.has_##f)) {                                                       \
		one = n++ == 0U ? #g "." #f : one;                                                 \
	}
	FIELDS(ABSENT)
	ABSENT(radio, tx_power_dbm)
	ABSENT(mesh, cost)
#undef ABSENT
	if (first != NULL) {
		*first = one;
	}
	return n;
}

bool onrp_mac_cfg_pb_complete(const onrp_cfg_MacConfig *m)
{
	return m != NULL && m->has_version && onrp_mac_cfg_pb_absent(m, NULL) == 0U;
}

int onrp_mac_cfg_pb_decode(const uint8_t *buf, size_t len, onrp_cfg_MacConfig *m)
{
	pb_istream_t s = pb_istream_from_buffer(buf, len);

	*m = (onrp_cfg_MacConfig)onrp_cfg_MacConfig_init_zero;
	return pb_decode(&s, onrp_cfg_MacConfig_fields, m) ? 0 : -EBADMSG;
}

int onrp_mac_cfg_pb_encode(const onrp_cfg_MacConfig *m, uint8_t *buf, size_t cap)
{
	pb_ostream_t s = pb_ostream_from_buffer(buf, cap);

	return pb_encode(&s, onrp_cfg_MacConfig_fields, m) ? (int)s.bytes_written : -ENOSPC;
}

void onrp_mac_cfg_range_pb(onrp_cfg_MacConfig *min, onrp_cfg_MacConfig *max)
{
	struct onrp_mac_cfg lo, hi;
	const struct onrp_airtime_profile *p;
	int32_t a = 0, b = 0;

	memset(&lo, 0, sizeof(lo));
	memset(&hi, 0, sizeof(hi));
#define RANGE(sym, path, l, h)                                                                     \
	lo.path = (__typeof__(lo.path))(l);                                                        \
	hi.path = (__typeof__(hi.path))(h);
	ONRP_CFG_RANGES(RANGE)
#undef RANGE
#define SPAN(msg, g, f, table, least)                                                              \
	code_span(table, least, &a, &b);                                                           \
	lo.g.f = (__typeof__(lo.g.f))a;                                                            \
	hi.g.f = (__typeof__(hi.g.f))b;
	CODED(SPAN)
#undef SPAN
	for (unsigned int side = 0; side < 2U; side++) {
		onrp_cfg_MacConfig *m = side == 0U ? min : max;

		if (m == NULL) {
			continue;
		}
		onrp_mac_cfg_diff_pb(side == 0U ? &lo : &hi, NULL, m);
		m->has_version = false;
		/* The airtime fields: their own ranges, whatever the profile. */
		m->airtime_count = 0;
		for (unsigned int k = 0; (p = onrp_airtime_profile_at(k)) != NULL; k++) {
			for (unsigned int i = 0; i < ONRP_AIRTIME_FIELDS; i++) {
				if ((p->tunable & (1U << i)) == 0U || m->airtime_count >= COUNT(m->airtime) ||
				    onrp_airtime_field_range(1U << i, &a, &b) != 0) {
					continue;
				}
				m->airtime[m->airtime_count++] = (onrp_cfg_Airtime){
					.profile = p->id,
					.field = pb_field((uint8_t)(1U << i)),
					.value = side == 0U ? a : b,
				};
			}
		}
	}
}

static const struct {
	uint8_t group, field, table;
	int32_t least;
} coded[] = {
#define ONE(msg, g, f, table, least)                                                               \
	{onrp_cfg_MacConfig_##g##_tag, onrp_cfg_##msg##_##f##_tag, table, least},
	CODED(ONE)
#undef ONE
};

bool onrp_mac_cfg_coded_pb(unsigned int i, onrp_cfg_Coded *out)
{
	int32_t v;

	if (i >= COUNT(coded)) {
		return false;
	}
	*out = (onrp_cfg_Coded)onrp_cfg_Coded_init_zero;
	out->group = coded[i].group;
	out->field = coded[i].field;
	for (unsigned int code = 0; code < 64U && out->values_count < COUNT(out->values); code++) {
		if (onrp_mac_code_value((enum onrp_mac_code)coded[i].table, (uint8_t)code, &v) == 0 &&
		    v >= coded[i].least) {
			out->values[out->values_count++] = v;
		}
	}
	return true;
}
