// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` shell commands on the gateway radio (uart0 console):
 *
 *   mac status             state, channel, next beacon, counters, children;
 *                          DLC / CVG counters; the send buffers in use
 *   mac children           the children: IDs, class, allocation, last seen;
 *                          each one's data: its DL TB, queued, transfer slot
 *   mac release <long_id>  release a child (Association Release, 5.8.6)
 *   mac send <long_id|eui64> <text>  the text to a child on the
 *                          application endpoint through DLC + CVG
 *                          (up to 256 octets, CVG segments): in the answer
 *                          to its next uplink or its next listen occurrence
 *   mac send-len <long_id|eui64> <n>  n generated octets the same way
 *   mac cfg, mac set       the MAC configuration (C2): gw_mac_cfg_shell.c
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>
#include <zephyr/sys/util.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>
#include <onrp/net.h>
#include <onrp/node_adv.h>

#include "gw_data.h"
#include "gw_mac.h"
#include "gw_mac_shell.h"
#include "link.h"

/* The data service's send buffers in use: whom each is for, how far, how
 * long it waits (one at a time under the node's lock, printed outside). */
static void send_bufs(const struct shell *sh, char *text, size_t cap)
{
	unsigned int used = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		struct onrp_mac *m = gw_mac_lock();
		int k;

		if (m == NULL) {
			return;
		}
		k = onrp_net_tx_format(onrp_node_net(gw_mac_node()), i, text, cap);
		gw_mac_unlock();
		if (k > 0) {
			shell_print(sh, "send buffer %s", text);
			used++;
		}
	}
	shell_print(sh, "send buffers: %u of %u in use", used, (unsigned int)ONRP_NET_TX_BUFS);
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_status st;
	char text[1024];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!gw_mac_running()) {
		gw_mac_shell_waits(sh); /* `!F`, `!C` or both */
	}
	gw_mac_shell_absent(sh); /* settings the host does not know yet */
	if (gw_mac_status(&st) != 0) {
		return -ENODEV;
	}
	(void)onrp_mac_status_format(&st, text, sizeof(text));
	shell_print(sh, "%s", text);

	struct onrp_net_stats ns;

	gw_data_stats(&ns);
	(void)onrp_net_stats_format(&ns, text, sizeof(text));
	shell_print(sh, "%s", text);
	(void)onrp_node_peer_format(gw_mac_node(), text, sizeof(text));
	shell_print(sh, "%s", text);
	send_bufs(sh, text, sizeof(text));
	return 0;
}

static int cmd_children(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_child_info c;
	char line[400];
	unsigned int i = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	while (gw_mac_child_get(i, &c) == 0) {
		struct onrp_mac *m;

		(void)onrp_mac_child_format(&c, line, sizeof(line));
		shell_print(sh, "%u: %s", i, line);
		/* Its data: where a message to it waits (under the node's lock,
		 * printed outside). */
		m = gw_mac_lock();
		if (m != NULL) {
			int k = onrp_mac_child_dl_format(m, c.long_id, line, sizeof(line));

			gw_mac_unlock();
			if (k > 0) {
				shell_print(sh, "   %s", line);
			}
		}
		i++;
	}
	shell_print(sh, "%u child(ren)", i);
	return 0;
}

static int cmd_release(const struct shell *sh, size_t argc, char **argv)
{
	char *end;
	unsigned long id = strtoul(argv[1], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[1] == '\0' || *end != '\0') {
		shell_error(sh, "not a Long RD ID: %s", argv[1]);
		return -EINVAL;
	}

	int err = gw_mac_release((uint32_t)id);

	if (err) {
		shell_error(sh, "%s", err == -ENOENT ? "no such child" : "MAC down");
		return err;
	}
	shell_print(sh, "release of 0x%08lx goes into its next listen occurrence", id);
	return 0;
}

/* The cell changes its channel without a break (rule F1). */
static int cmd_move(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long ch = argc > 1 ? strtoul(argv[1], NULL, 0) : 0UL;
	struct onrp_mac *m = gw_mac_lock();
	int err;

	if (m == NULL) {
		shell_error(sh, "MAC down");
		return -EAGAIN;
	}
	err = onrp_mac_ft_channel_move(m, (uint16_t)ch);
	gw_mac_unlock();
	if (err) {
		shell_error(sh, "%s (%d)", err == -EALREADY ? "a change is under way" : "refused", err);
		return err;
	}
	shell_print(sh, "the cell changes its channel (%s): announced now, see the log",
		    ch != 0UL ? "as given" : "the best other one of a scan");
	return 0;
}

/* A Long RD ID (0x… or decimal), or an EUI-64 (16 hex digits, ':' / '-'
 * allowed): the fleet table's or a pseudo one (doc/gateway/host-link.org). */
static bool child_id(const char *arg, uint32_t *id)
{
	char hex[2U * LINK_EUI64_LEN + 1U];
	uint8_t eui[LINK_EUI64_LEN];
	size_t n = 0;
	char *end;

	for (const char *p = arg; *p != '\0' && n < sizeof(hex); p++) {
		if (*p != ':' && *p != '-') {
			hex[n++] = *p;
		}
	}
	if (n == 2U * LINK_EUI64_LEN && strncmp(arg, "0x", 2) != 0 &&
	    hex2bin(hex, n, eui, sizeof(eui)) == sizeof(eui)) {
		return link_long_id_of(eui, id);
	}

	unsigned long v = strtoul(arg, &end, 0);

	*id = (uint32_t)v;
	return *arg != '\0' && *end == '\0';
}

/* `mac send-q1`: the next send_to() goes with QoS 1. */
static enum onrp_node_qos send_qos = ONRP_NODE_QOS_0;

static int send_to(const struct shell *sh, const char *who, const uint8_t *data, size_t n)
{
	enum onrp_node_qos qos = send_qos;
	uint32_t id;
	size_t max;

	if (!child_id(who, &id)) {
		shell_error(sh, "not a Long RD ID, or an EUI-64 the radio knows: %s", who);
		return -EINVAL;
	}

	/* A pledge gets it over its join link, on the CoJP endpoint —
	 * the only one that passes there. */
	bool pledge = gw_data_is_pledge(id);
	uint16_t ep = pledge ? ONRP_CVG_EP_COJP : ONRP_NODE_ENDPOINT_APP;
	int h;

	send_qos = ONRP_NODE_QOS_0;
	h = gw_data_send(id, ep, pledge ? ONRP_NODE_QOS_0 : qos, data, n, pledge, &max);

	if (h == -EMSGSIZE) {
		shell_error(sh, "%u octets, at most %u (the reassembly buffer)", (unsigned int)n,
			    (unsigned int)max);
		return h;
	}
	if (h < 0) {
		shell_error(sh, "%s (%d)", h == -EAGAIN ? "no such child, or MAC down"
				 : h == -ENOBUFS ? "too many messages waiting" : "refused", h);
		return h;
	}
	shell_print(sh, "data %d: %u octets for 0x%08x on the %s endpoint%s (its next uplink or "
			"listen occurrence; longer ones in CVG segments)", h, (unsigned int)n, id,
		    pledge ? "CoJP (pledge, no MAC security)" : "application",
		    !pledge && qos == ONRP_NODE_QOS_1 ? ", QoS 1: repeated until the node confirms"
						      : "");
	return 0;
}

static uint8_t sdu[ONRP_NET_SDU_MAX + 1]; /* the shell's thread only */

static int cmd_send(const struct shell *sh, size_t argc, char **argv)
{
	size_t n = 0;

	for (size_t i = 2; i < argc; i++) { /* the words joined by spaces */
		size_t l = strlen(argv[i]);

		if (i > 2 && n < sizeof(sdu)) {
			sdu[n++] = ' ';
		}
		l = l < sizeof(sdu) - n ? l : sizeof(sdu) - n;
		memcpy(&sdu[n], argv[i], l);
		n += l;
	}
	return send_to(sh, argv[1], sdu, n);
}

static int cmd_send_q1(const struct shell *sh, size_t argc, char **argv)
{
	send_qos = ONRP_NODE_QOS_1;
	return cmd_send(sh, argc, argv);
}

static int cmd_send_len(const struct shell *sh, size_t argc, char **argv)
{
	char *end;
	unsigned long n = strtoul(argv[2], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[2] == '\0' || *end != '\0' || n == 0 || n > sizeof(sdu)) {
		shell_error(sh, "1 .. %u octets", ONRP_NET_SDU_MAX);
		return -EINVAL;
	}
	/* "0123456789abcdef…": the receiver sees where a segment went missing. */
	for (unsigned long i = 0; i < n; i++) {
		sdu[i] = (uint8_t)"0123456789abcdef"[i % 16U];
	}
	return send_to(sh, argv[1], sdu, n);
}

SHELL_STATIC_SUBCMD_SET_CREATE(mac_cmds,
			       SHELL_CMD(status, NULL, "FT state, channel, counters", cmd_status),
			       SHELL_CMD(children, NULL, "children and their allocations", cmd_children),
			       SHELL_CMD_ARG(release, NULL, "<long_id>: release a child", cmd_release, 2, 0),
			       SHELL_CMD_ARG(move, NULL,
					     "[channel]: the cell changes its channel without a break",
					     cmd_move, 1, 1),
			       SHELL_CMD_ARG(send, NULL, "<long_id|eui64> <text>: to a child", cmd_send,
					     3, 17),
			       SHELL_CMD_ARG(send-q1, NULL,
					     "<long_id|eui64> <text>: the same with QoS 1",
					     cmd_send_q1, 3, 16),
			       SHELL_CMD_ARG(send-len, NULL, "<long_id|eui64> <n>: n generated octets",
					     cmd_send_len, 3, 0),
			       SHELL_CMD(cfg, NULL, "the configuration (C2) by key", gw_mac_shell_cfg),
			       SHELL_CMD_ARG(set, NULL, "<key> <value>: change one key",
					     gw_mac_shell_set, 3, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mac, &mac_cmds, "OpenNR+ MAC FT (doc/stack/mac.org)", cmd_status);
