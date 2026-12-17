// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Code ↔ value tables of TS 103 636-4. Enumerated fields: the first
 * listed value is code 0 (cl. 6.4.1).
 */

#include <errno.h>
#include <stddef.h>

#include <onrp/mac/codes.h>

struct code_table {
	const int32_t *v;
	uint8_t n;
	uint8_t first; /* first defined code */
};

/* Table 6.4.2.2-1 */
static const int32_t nb_period_ms[] = {50, 100, 500, 1000, 1500, 2000, 4000};
static const int32_t cb_period_ms[] = {10, 50, 100, 500, 1000, 1500, 2000, 4000,
				       8000, 16000, 32000};
/* Table 6.4.2.3-1 */
static const int32_t count_to_trigger[] = {1, 2, 3, 4, 5, 6, 7, 8,
					   16, 24, 32, 40, 48, 64, 128, 256};
static const int32_t quality_db[] = {0, 3, 6, 9};
/* Table 6.4.2.4-1: 0.105 ms … 500 ms, in µs */
static const int32_t harq_retx_delay_us[] = {
	105, 200, 400, 800, 1000, 2000, 4000, 6000, 8000, 10000, 20000,
	30000, 40000, 50000, 60000, 70000, 80000, 90000, 100000, 120000,
	140000, 160000, 180000, 200000, 240000, 280000, 320000, 360000,
	400000, 450000, 500000,
};
/* Table 6.4.2.5-2 */
static const int32_t reject_timer_s[] = {0, 5, 10, 30, 60, 120, 180, 300, 600};
/* Table 6.4.3.3-2: codes 0010..1011 */
static const int32_t sched_res_failure_ms[] = {20, 50, 100, 200, 500, 1000, 1500,
					       3000, 4000, 5000};
/* Table 6.4.3.18-1 */
static const int32_t dl_data_rx_ms[] = {0, 5, 10, 20, 40, 80};
static const int32_t ul_period_s[] = {10, 20, 48, 90, 300, 600, 1800, 3600,
				      21600, 43200, 86400, 172800};
/* Table 6.4.3.16-1: codes 1..19 (0: interval not defined) */
static const int32_t sr_validity_s[] = {1, 2, 10, 30, 60, 120, 300, 600, 1800, 3600, 7200,
					18000, 36000, 72000, 180000, 360000, 720000, 1800000,
					3600000};
/* Table 6.4.3.13-1: …, 4000 ms, "unknown" */
static const int32_t rd_status_duration_ms[] = {50, 100, 200, 400, 600, 800, 1000,
						1500, 2000, 3000, 4000, -1};
/* Table 6.2.1-3b: codes 0100..1111 */
static const int32_t cluster_tx_power_dbm[] = {-12, -8, -4, 0, 4, 7, 10, 13,
					       16, 19, 21, 23};

#define TABLE(a, f) {(a), (uint8_t)(sizeof(a) / sizeof((a)[0])), (f)}

static const struct code_table tables[ONRP_MAC_CODE_COUNT] = {
	[ONRP_MAC_CODE_NB_PERIOD_MS] = TABLE(nb_period_ms, 0),
	[ONRP_MAC_CODE_CB_PERIOD_MS] = TABLE(cb_period_ms, 0),
	[ONRP_MAC_CODE_COUNT_TO_TRIGGER] = TABLE(count_to_trigger, 0),
	[ONRP_MAC_CODE_QUALITY_DB] = TABLE(quality_db, 0),
	[ONRP_MAC_CODE_HARQ_RETX_DELAY_US] = TABLE(harq_retx_delay_us, 0),
	[ONRP_MAC_CODE_REJECT_TIMER_S] = TABLE(reject_timer_s, 0),
	[ONRP_MAC_CODE_SCHED_RES_FAILURE_MS] = TABLE(sched_res_failure_ms, 2),
	[ONRP_MAC_CODE_DL_DATA_RX_MS] = TABLE(dl_data_rx_ms, 0),
	[ONRP_MAC_CODE_UL_PERIOD_S] = TABLE(ul_period_s, 0),
	[ONRP_MAC_CODE_SR_VALIDITY_S] = TABLE(sr_validity_s, 1),
	[ONRP_MAC_CODE_RD_STATUS_DURATION_MS] = TABLE(rd_status_duration_ms, 0),
	[ONRP_MAC_CODE_CLUSTER_TX_POWER_DBM] = TABLE(cluster_tx_power_dbm, 4),
};

int onrp_mac_code_value(enum onrp_mac_code table, uint8_t code, int32_t *value)
{
	const struct code_table *t;

	if ((unsigned int)table >= ONRP_MAC_CODE_COUNT || value == NULL) {
		return -EINVAL;
	}
	t = &tables[table];
	if (code < t->first || code - t->first >= t->n) {
		return -EINVAL;
	}
	*value = t->v[code - t->first];
	return 0;
}

int onrp_mac_code_find(enum onrp_mac_code table, int32_t value)
{
	const struct code_table *t;

	if ((unsigned int)table >= ONRP_MAC_CODE_COUNT) {
		return -EINVAL;
	}
	t = &tables[table];
	for (uint8_t i = 0; i < t->n; i++) {
		if (t->v[i] == value) {
			return t->first + i;
		}
	}
	return -EINVAL;
}
