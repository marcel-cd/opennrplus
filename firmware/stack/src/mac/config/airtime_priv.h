// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the airtime profiles between the registry
 * (cfg_airtime.c), the values in the configuration (cfg_airtime_keys.c)
 * and the key table (cfg_keys.c). Not an API.
 */

#ifndef ONRP_MAC_AIRTIME_PRIV_H_
#define ONRP_MAC_AIRTIME_PRIV_H_

#include <stdint.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/config.h>

/* The selector in use, NULL none (cfg_airtime_std.c). */
onrp_airtime_selector_t mac_airtime_selector(void);
/* A field's index by its name ("repetition", ...), -1 none. */
int mac_airtime_field_by_name(const char *name);
/* Field i of a link (the order of ONRP_AIRTIME_REPETITION ...). */
int32_t mac_airtime_field_value(const struct onrp_airtime_link *l, unsigned int i);
void mac_airtime_field_set(struct onrp_airtime_link *l, unsigned int i, int32_t v);

/* A tunable field of a registered profile, by numbers (the configuration):
 * -ENOENT none such, -ERANGE, -ENOSPC. */
int mac_cfg_airtime_set(struct onrp_mac_cfg *c, uint8_t profile, uint8_t field, int32_t value);
/* "airtime.<profile>.<field>", the names people type (the shell): set /
 * get by name (-ENOENT: no registered profile has it; set: -ERANGE,
 * -ENOSPC). */
int mac_cfg_airtime_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value);
int mac_cfg_airtime_key_get(const struct onrp_mac_cfg *c, const char *key, int32_t *value);
/* The i-th one's name, in a buffer the next call overwrites; NULL past
 * the last. */
const char *mac_cfg_airtime_key_name(unsigned int i);

#endif /* ONRP_MAC_AIRTIME_PRIV_H_ */
