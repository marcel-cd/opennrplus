// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `update` on the gateway radio (plan 7.1c, doc/node/update.org): the node
 * update it gives its children —
 *
 *   update     its state; the control element and its CDD number (the
 *              host's); the child served: how far, how fast, in its
 *              transfer slot or not; the ones waiting their turn; the
 *              transfer slot's region and TBs; the reads of the host's
 *              file over the link (how many, how long)
 */

#include <errno.h>

#include <zephyr/shell/shell.h>
#include <zephyr/sys/util.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/core.h>
#include <onrp/node.h>
#include <onrp/node_adv.h>

#include "gw_mac.h"
#include "gw_update.h"

static const char *const state_str[] = {"idle", "retrieve", "distribute"};
static const char *const action_str[] = {"none", "distribute", "take into use",
					 "take into use after the delay"};

static void control(const struct shell *sh, const struct gw_update_stats *u)
{
	uint8_t item[ONRP_OTA_CTL_MAX], seq = 0;
	int n = onrp_node_config_data_get(gw_mac_node(), ONRP_CVG_EP_OTA, item, sizeof(item), &seq);

	if (!u->have_ctl) {
		shell_print(sh, "control  none (the host's: %u)", u->seq);
		return;
	}
	shell_print(sh, "control  process %u, file 0x%04x, %u octets, %s; CDD number %u (the "
		    "host's %u)%s",
		    u->ctl.process, u->ctl.image, (unsigned int)u->ctl.length,
		    u->ctl.action < ARRAY_SIZE(action_str) ? action_str[u->ctl.action] : "?", seq,
		    u->seq, n > 0 ? "" : ", not in the CDD");
}

static void served(const struct shell *sh, const struct onrp_ota_status *st)
{
	if (st->child == 0U) {
		shell_print(sh, "serving  none");
	} else {
		shell_print(sh, "serving  0x%08x: %u of %u octets sent, %u octets/s, %s",
			    (unsigned int)st->child, (unsigned int)st->child_off,
			    (unsigned int)st->total, (unsigned int)st->rate,
			    st->child_fast ? "in its transfer slot" : "as messages (no slot yet)");
	}
	if (st->n_queue == 0U) {
		shell_print(sh, "waiting  none");
	} else {
		shell_fprintf(sh, SHELL_NORMAL, "waiting  %u, in turn:", st->n_queue);
		for (uint8_t i = 0; i < MIN(st->n_queue, (uint8_t)ARRAY_SIZE(st->queue)); i++) {
			shell_fprintf(sh, SHELL_NORMAL, " 0x%08x", (unsigned int)st->queue[i]);
		}
		shell_fprintf(sh, SHELL_NORMAL, "%s\n",
			      st->n_queue > ARRAY_SIZE(st->queue) ? " ..." : "");
	}
	shell_print(sh, "done     %u completed, %u waited their turn, %u told high load",
		    (unsigned int)st->stats.served, (unsigned int)st->stats.queued,
		    (unsigned int)st->stats.high_load);
}

static int cmd_update(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_node *node = gw_mac_node();
	struct onrp_mac *ft = onrp_node_ft(node);
	struct onrp_mac_xfer_status xs = {0};
	struct onrp_ota_status st;
	struct gw_update_stats u;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (onrp_node_update_status(node, &st) != 0) {
		shell_error(sh, "the node is not set up");
		return -ENODEV;
	}
	gw_update_stats(&u);
	shell_print(sh, "state    %s%s", st.state < ARRAY_SIZE(state_str) ? state_str[st.state] : "?",
		    st.complete ? ", the host's file checked" : "");
	control(sh, &u);
	served(sh, &st);
	onrp_node_lock(node);
	if (ft != NULL) {
		(void)onrp_mac_xfer_status(ft, &xs);
	}
	onrp_node_unlock(node);
	shell_print(sh, "slot     UL %u (%u subslots), DL %u (%u); TBs %u, delivered %u (%llu "
		    "octets), again %u, lost %u",
		    xs.ul, xs.len, xs.dl, xs.dlen, (unsigned int)xs.tbs, (unsigned int)xs.acked,
		    (unsigned long long)xs.octets, (unsigned int)xs.retx, (unsigned int)xs.lost);
	shell_print(sh, "host     %u reads, %u octets, %u us each (longest %u us), %u not answered",
		    (unsigned int)u.reads, (unsigned int)u.octets,
		    u.reads != 0U ? (unsigned int)(u.us / u.reads) : 0U, (unsigned int)u.us_max,
		    (unsigned int)u.timeouts);
	return 0;
}

SHELL_CMD_REGISTER(update, NULL, "The node update it gives its children (plan 7.1c)", cmd_update);
