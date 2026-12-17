// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC configuration as protobuf (rule C2): MacConfig of
 * proto/mac-config_001.proto, nanopb's struct, to and from struct
 * onrp_mac_cfg. Settings travel only so — numbered, nested, never by name.
 * Needs nanopb (CONFIG_NANOPB; the gateway host's
 * own generation).
 */

#ifndef ONRP_MAC_CONFIG_PB_H_
#define ONRP_MAC_CONFIG_PB_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/config.h>

#include "mac-config_001.pb.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A valid configuration encodes within this (every field at its highest,
 * ONRP_MAC_AIRTIME_KV_MAX airtime entries: the test); nanopb's
 * onrp_cfg_MacConfig_size assumes 5-octet values and 24 entries. */
#define ONRP_MAC_CFG_PB_MAX 384U

/* The fields m sets, into c: each within its type (-ERANGE; mesh
 * source_routing above 1, an earlier version's hop limit, is 1); an airtime
 * entry for a registered profile's tunable field within the field's range
 * (-ERANGE, -ENOSPC), one for a profile or field this firmware lacks
 * skipped. c unchanged on an error; onrp_mac_cfg_validate() is the
 * caller's. Returns the airtime entries skipped. */
int onrp_mac_cfg_from_pb(struct onrp_mac_cfg *c, const onrp_cfg_MacConfig *m);
/* Every field of c into m; the airtime: every tunable field of every
 * registered profile, as c sets it. */
void onrp_mac_cfg_to_pb(const struct onrp_mac_cfg *c, onrp_cfg_MacConfig *m);
/* Only the fields in which c differs from base (what a network changed). */
void onrp_mac_cfg_diff_pb(const struct onrp_mac_cfg *c, const struct onrp_mac_cfg *base,
			  onrp_cfg_MacConfig *m);
/* Whether m names a whole configuration: its version and every field of
 * every group, as onrp_mac_cfg_to_pb() writes them (what the gateway's
 * host sends its radio, `!C`). The airtime entries do not count: a
 * profile's field without one is the profile's own. */
bool onrp_mac_cfg_pb_complete(const onrp_cfg_MacConfig *m);
/* How many fields of the groups m lacks, and the key of the first one
 * into *first ("beacon.network_channel"; NULL: none is missing; first may
 * be NULL). A sender built before a field existed does not send it: its
 * receiver keeps the value it has, or was built with
 * (onrp_mac_cfg_defaults()). m not NULL. */
unsigned int onrp_mac_cfg_pb_absent(const onrp_cfg_MacConfig *m, const char **first);
/* The safe ranges (onrp_mac_cfg_validate()'s, the code tables' ends, the
 * airtime fields' of every registered profile): the lowest into min, the
 * highest into max; either may be NULL. */
void onrp_mac_cfg_range_pb(onrp_cfg_MacConfig *min, onrp_cfg_MacConfig *max);
/* The i-th field with a TS 103 636-4 code table and its values; false
 * past the last. */
bool onrp_mac_cfg_coded_pb(unsigned int i, onrp_cfg_Coded *out);

/* The octets: decode (-EBADMSG), encode (octets written, -ENOSPC). */
int onrp_mac_cfg_pb_decode(const uint8_t *buf, size_t len, onrp_cfg_MacConfig *m);
int onrp_mac_cfg_pb_encode(const onrp_cfg_MacConfig *m, uint8_t *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_CONFIG_PB_H_ */
