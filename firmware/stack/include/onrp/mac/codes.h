// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Code ↔ value tables of TS 103 636-4 (enumerated fields, cl. 6.4.1:
 * the first listed value is code 0). The message / IE structs hold
 * codes; these convert them.
 */

#ifndef ONRP_MAC_CODES_H_
#define ONRP_MAC_CODES_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Network Beacon period, Table 6.4.2.2-1 (7..15 reserved). */
enum onrp_mac_nb_period {
	ONRP_MAC_NB_PERIOD_50MS = 0,
	ONRP_MAC_NB_PERIOD_100MS,
	ONRP_MAC_NB_PERIOD_500MS,
	ONRP_MAC_NB_PERIOD_1000MS,
	ONRP_MAC_NB_PERIOD_1500MS,
	ONRP_MAC_NB_PERIOD_2000MS,
	ONRP_MAC_NB_PERIOD_4000MS,
};

/* Cluster Beacon period, Table 6.4.2.2-1 (11..15 reserved). */
enum onrp_mac_cb_period {
	ONRP_MAC_CB_PERIOD_10MS = 0,
	ONRP_MAC_CB_PERIOD_50MS,
	ONRP_MAC_CB_PERIOD_100MS,
	ONRP_MAC_CB_PERIOD_500MS,
	ONRP_MAC_CB_PERIOD_1000MS,
	ONRP_MAC_CB_PERIOD_1500MS,
	ONRP_MAC_CB_PERIOD_2000MS,
	ONRP_MAC_CB_PERIOD_4000MS,
	ONRP_MAC_CB_PERIOD_8000MS,
	ONRP_MAC_CB_PERIOD_16000MS,
	ONRP_MAC_CB_PERIOD_32000MS,
};

enum onrp_mac_code {
	ONRP_MAC_CODE_NB_PERIOD_MS,          /* Table 6.4.2.2-1 */
	ONRP_MAC_CODE_CB_PERIOD_MS,          /* Table 6.4.2.2-1 */
	ONRP_MAC_CODE_COUNT_TO_TRIGGER,      /* Table 6.4.2.3-1, times */
	ONRP_MAC_CODE_QUALITY_DB,            /* Table 6.4.2.3-1, RelQuality / MinQuality */
	ONRP_MAC_CODE_HARQ_RETX_DELAY_US,    /* Table 6.4.2.4-1, MAX HARQ Re-TX / Re-RX */
	ONRP_MAC_CODE_REJECT_TIMER_S,        /* Table 6.4.2.5-2 */
	ONRP_MAC_CODE_SCHED_RES_FAILURE_MS,  /* Table 6.4.3.3-2 */
	ONRP_MAC_CODE_DL_DATA_RX_MS,         /* Table 6.4.3.18-1 */
	ONRP_MAC_CODE_UL_PERIOD_S,           /* Table 6.4.3.18-1 */
	ONRP_MAC_CODE_SR_VALIDITY_S,         /* Table 6.4.3.16-1, codes 1.. (0: not defined) */
	ONRP_MAC_CODE_RD_STATUS_DURATION_MS, /* Table 6.4.3.13-1, -1 = unknown */
	ONRP_MAC_CODE_CLUSTER_TX_POWER_DBM,  /* Table 6.2.1-3b (Clusters Max TX Power) */
	ONRP_MAC_CODE_COUNT,
};

/* Value of a code; -EINVAL if the code is reserved. */
int onrp_mac_code_value(enum onrp_mac_code table, uint8_t code, int32_t *value);
/* Code of an exact value, or -EINVAL. */
int onrp_mac_code_find(enum onrp_mac_code table, int32_t value);

static inline int onrp_mac_cb_period_code(uint32_t ms)
{
	return onrp_mac_code_find(ONRP_MAC_CODE_CB_PERIOD_MS, (int32_t)ms);
}

static inline int onrp_mac_nb_period_code(uint32_t ms)
{
	return onrp_mac_code_find(ONRP_MAC_CODE_NB_PERIOD_MS, (int32_t)ms);
}

/* Period in ms of a code, or -EINVAL. */
static inline int32_t onrp_mac_cb_period_ms(uint8_t code)
{
	int32_t v;
	int err = onrp_mac_code_value(ONRP_MAC_CODE_CB_PERIOD_MS, code, &v);

	return err ? err : v;
}

static inline int32_t onrp_mac_nb_period_ms(uint8_t code)
{
	int32_t v;
	int err = onrp_mac_code_value(ONRP_MAC_CODE_NB_PERIOD_MS, code, &v);

	return err ? err : v;
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_CODES_H_ */
