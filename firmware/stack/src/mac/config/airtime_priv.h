// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the airtime policies (plan 4.7) between the registry
 * (cfg_airtime.c), the values in the configuration (cfg_airtime_keys.c)
 * and the key table (cfg_keys.c). Not an API.
 */

#ifndef ONRP_MAC_AIRTIME_PRIV_H_
#define ONRP_MAC_AIRTIME_PRIV_H_

#include <stdint.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/config.h>

/* A key's hash (FNV-1a, 32 bits); that of policy p's field i. */
uint32_t mac_airtime_hash(const char *key);
uint32_t mac_airtime_key_hash(const struct onrp_airtime_policy *p, unsigned int i);
/* The tunable field (*field: its index) of a registered policy with
 * that key hash, or NULL. */
const struct onrp_airtime_policy *mac_airtime_by_hash(uint32_t h, unsigned int *field);
/* Field i of a link (the order of ONRP_AIRTIME_REPETITION ...). */
int32_t mac_airtime_field_value(const struct onrp_airtime_link *l, unsigned int i);
void mac_airtime_field_set(struct onrp_airtime_link *l, unsigned int i, int32_t v);

/* "airtime.<policy>.<field>" keys of the tunable fields: set / get by
 * name (-ENOENT: no registered policy has it; set: -ERANGE, -ENOSPC). */
int mac_cfg_airtime_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value);
int mac_cfg_airtime_key_get(const struct onrp_mac_cfg *c, const char *key, int32_t *value);
/* The i-th one's name, in a buffer the next call overwrites; NULL past
 * the last. */
const char *mac_cfg_airtime_key_name(unsigned int i);

#endif /* ONRP_MAC_AIRTIME_PRIV_H_ */
