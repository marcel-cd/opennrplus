// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the airtime policies (plan 4.7) between the registry
 * (cfg_airtime.c) and the key table (cfg_keys.c). Not an API.
 */

#ifndef ONRP_MAC_AIRTIME_PRIV_H_
#define ONRP_MAC_AIRTIME_PRIV_H_

#include <stdint.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/config.h>

/* "airtime.<policy>.<field>" keys of the tunable fields: set / get by
 * name (-ENOENT: no registered policy has it; set: -ERANGE, -ENOSPC). */
int mac_cfg_airtime_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value);
int mac_cfg_airtime_key_get(const struct onrp_mac_cfg *c, const char *key, int32_t *value);
/* The i-th one's name, in a buffer the next call overwrites; NULL past
 * the last. */
const char *mac_cfg_airtime_key_name(unsigned int i);

#endif /* ONRP_MAC_AIRTIME_PRIV_H_ */
