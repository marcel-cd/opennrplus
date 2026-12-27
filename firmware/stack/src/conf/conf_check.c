// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The settings file, checked when building (doc/stack/
 * settings.md): a runtime key's initial value out of its safe range, or
 * fixed settings that do not fit together, stop the build here, with
 * the setting named. The coded keys (beacon periods, countToTrigger,
 * quality, rejectTime, ULPeriod) are checked against their code tables
 * when the MAC starts (onrp_mac_cfg_validate()). No code: assertions
 * only. Zephyr builds (Kconfig.conf).
 */

#include <zephyr/toolchain.h>

#include <onrp/mac/config.h>
#include <onrp/mac/state.h>
#include <onrp/phy/tbs_table.h>

#include "../mac/config/cfg_ranges.h"

#define RANGE(sym, field, lo, hi)                                                                  \
	BUILD_ASSERT(CONFIG_ONRP_CFG_##sym >= (lo) && CONFIG_ONRP_CFG_##sym <= (hi),               \
		     "settings file: CONFIG_ONRP_CFG_" #sym " (" #field ") is out of its safe range " \
		     #lo ".." #hi);
ONRP_CFG_RANGES(RANGE)
#undef RANGE

BUILD_ASSERT(CONFIG_ONRP_CFG_RACH_CW_MIN_SIG <= CONFIG_ONRP_CFG_RACH_CW_MAX_SIG,
	     "settings file: CONFIG_ONRP_CFG_RACH_CW_MIN_SIG above CONFIG_ONRP_CFG_RACH_CW_MAX_SIG");
/* Rule E1: routers are children too. */
BUILD_ASSERT(CONFIG_ONRP_CFG_MESH_ROUTERS_PER_PARENT <= CONFIG_ONRP_CFG_ASSOC_MAX_CHILDREN,
	     "settings file: CONFIG_ONRP_CFG_MESH_ROUTERS_PER_PARENT above "
	     "CONFIG_ONRP_CFG_ASSOC_MAX_CHILDREN");

/* What leaves a cell no free frame, and a router no door (cfg_ranges.h). */
BUILD_ASSERT(CONFIG_ONRP_CFG_BEACON_CLUSTER_PERIOD_MS >= ONRP_CFG_CB_PERIOD_MIN_MS,
	     "settings file: CONFIG_ONRP_CFG_BEACON_CLUSTER_PERIOD_MS below 50");
BUILD_ASSERT(CONFIG_ONRP_CFG_BEACON_NETWORK_PERIOD_MS >= ONRP_CFG_NB_PERIOD_MIN_MS,
	     "settings file: CONFIG_ONRP_CFG_BEACON_NETWORK_PERIOD_MS below 100");
BUILD_ASSERT(CONFIG_ONRP_CFG_MESH_ROUTERS_PER_PARENT == 0 ||
		     CONFIG_ONRP_CFG_RACH_EVERY_FRAMES % ONRP_CFG_DOOR_GRID == 0,
	     "settings file: CONFIG_ONRP_CFG_RACH_EVERY_FRAMES must be a multiple of 5 while "
	     "CONFIG_ONRP_CFG_MESH_ROUTERS_PER_PARENT is above 0");

/* The fixed settings (onrp_mac_fixed_check() checks the same at init). */
#define MCS  CONFIG_ONRP_NET_MCS
#define PART CONFIG_ONRP_NET_PART_LEN
#define DOOR CONFIG_ONRP_NET_DOOR

BUILD_ASSERT(MCS >= 0 && MCS <= 4, "settings file: CONFIG_ONRP_NET_MCS out of 0..4");
BUILD_ASSERT(PART >= ONRP_MAC_PART_MIN && PART <= ONRP_MAC_PART_MAX,
	     "settings file: CONFIG_ONRP_NET_PART_LEN out of 2..8 subslots");
BUILD_ASSERT(ONRP_PHY_TBS_OCTETS(MCS, PART) > 0 &&
		     ONRP_PHY_TBS_OCTETS(MCS, PART) <= CONFIG_ONRP_PHY_RX_MAX_LEN &&
		     ONRP_PHY_TBS_OCTETS(MCS, PART) <= 256,
	     "settings file: the transport block of CONFIG_ONRP_NET_MCS and "
	     "CONFIG_ONRP_NET_PART_LEN exceeds CONFIG_ONRP_PHY_RX_MAX_LEN or 256 octets");
/* The update's TBs: a DL part longer than a link's part. */
BUILD_ASSERT(CONFIG_ONRP_PHY_RX_MAX_LEN >= 256,
	     "settings file: CONFIG_ONRP_PHY_RX_MAX_LEN below 256 octets");
BUILD_ASSERT(DOOR >= 2 * PART && DOOR <= 32,
	     "settings file: CONFIG_ONRP_NET_DOOR must hold two parts (2 x CONFIG_ONRP_NET_PART_LEN) "
	     "and at most 32 subslots");
BUILD_ASSERT(DOOR > 16 || ONRP_PHY_TBS_OCTETS(MCS, DOOR) >= (int)ONRP_MAC_PDU_MAX,
	     "settings file: an Association Request does not fit CONFIG_ONRP_NET_DOOR");
BUILD_ASSERT(CONFIG_ONRP_NET_SECURITY == 0 || CONFIG_ONRP_NET_SECURITY == 1,
	     "settings file: CONFIG_ONRP_NET_SECURITY must be 0 or 1");
BUILD_ASSERT(CONFIG_ONRP_NET_SDU_MAX >= 16 && CONFIG_ONRP_NET_TX_BUFS >= 1 &&
		     CONFIG_ONRP_NET_RX_BUFS >= 1,
	     "settings file: the message buffers are too small");
BUILD_ASSERT(CONFIG_ONRP_NET_SDU_SHORT >= 16 &&
		     CONFIG_ONRP_NET_SDU_SHORT <= CONFIG_ONRP_NET_SDU_MAX &&
		     CONFIG_ONRP_NET_SDU_MAX <= 4095,
	     "CONFIG_ONRP_NET_SDU_SHORT must be 16 .. CONFIG_ONRP_NET_SDU_MAX, that at most 4095");
BUILD_ASSERT(CONFIG_ONRP_NET_TX_DISCARD_MS >= 1000 && CONFIG_ONRP_NET_TX_DISCARD_MS <= 60000,
	     "settings file: CONFIG_ONRP_NET_TX_DISCARD_MS out of 1000..60000 (Table 5.3.3.2-2)");
BUILD_ASSERT(CONFIG_ONRP_NET_RX_DISCARD_MS >= 1000,
	     "settings file: CONFIG_ONRP_NET_RX_DISCARD_MS below 1000");
