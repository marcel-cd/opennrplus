// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` shell commands on the gateway radio (uart0 console):
 *
 *   mac status             state, channel, next beacon, counters, children;
 *                          DLC / CVG counters
 *   mac children           the children: IDs, class, allocation, last seen
 *   mac release <long_id>  release a child (Association Release, 5.8.6)
 *   mac send <long_id|eui64> <text>  the text to a child on the
 *                          application endpoint through DLC + CVG (4.3a;
 *                          up to 256 octets, CVG segments): in the answer
 *                          to its next uplink or its next listen occurrence
 *   mac send-len <long_id|eui64> <n>  n generated octets the same way
 *   mac cfg                the MAC configuration (C2) by key
 *   mac set <key> <value>  change one key; applies at once (C2). The
 *                          channel comes from `!F` (radio.channel is
 *                          replaced at the next start).
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>
#include <zephyr/sys/util.h>

#include <onrp/mac/core.h>
#include <onrp/mac/data.h>
#include <onrp/net.h>

#include "gw_data.h"
#include "gw_mac.h"
#include "link.h"

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_status st;
	char text[1024];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!gw_mac_running()) {
		shell_print(sh, "MAC down (no complete `!F` yet — 'link cfg')");
	}
	if (gw_mac_status(&st) != 0) {
		return -ENODEV;
	}
	(void)onrp_mac_status_format(&st, text, sizeof(text));
	shell_print(sh, "%s", text);

	struct onrp_net_stats ns;

	gw_data_stats(&ns);
	(void)onrp_net_stats_format(&ns, text, sizeof(text));
	shell_print(sh, "%s", text);
	return 0;
}

static int cmd_children(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_child_info c;
	char line[240];
	unsigned int i = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	while (gw_mac_child_get(i, &c) == 0) {
		(void)onrp_mac_child_format(&c, line, sizeof(line));
		shell_print(sh, "%u: %s", i, line);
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

/* The cell changes its channel without a break (rule F1, plan 4.5e). */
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

/* `mac send-q1` (plan 4.5f): the next send_to() goes with QoS 1. */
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

	/* A pledge (4.3b) gets it over its join link, on the CoJP endpoint —
	 * the only one that passes there. */
	bool pledge = gw_data_is_pledge(id);
	uint16_t ep = pledge ? ONRP_CVG_EP_COJP : ONRP_CVG_EP_APP;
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

static int cmd_send(const struct shell *sh, size_t argc, char **argv)
{
	static uint8_t sdu[ONRP_NET_SDU_MAX + 1];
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
	static uint8_t sdu[ONRP_NET_SDU_MAX + 1];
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

static int cmd_cfg(const struct shell *sh, size_t argc, char **argv)
{
	const struct onrp_mac_cfg *c = gw_mac_cfg();
	const char *k;
	int32_t v;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	for (unsigned int i = 0; (k = onrp_mac_cfg_key_name(i)) != NULL; i++) {
		if (onrp_mac_cfg_key_get(c, k, &v) == 0) {
			shell_print(sh, "%-34s %d", k, (int)v);
		}
	}
	return 0;
}

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_cfg *c = gw_mac_cfg();
	struct onrp_mac_cfg old = *c;
	const char *why = NULL;
	char *end;
	long v = strtol(argv[2], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[2] == '\0' || *end != '\0') {
		shell_error(sh, "not a number: %s", argv[2]);
		return -EINVAL;
	}

	int err = onrp_mac_cfg_key_set(c, argv[1], (int32_t)v);

	if (err == -ENOENT) {
		shell_error(sh, "unknown key %s ('mac cfg' lists them)", argv[1]);
		return err;
	}
	if (err == 0) {
		err = gw_mac_cfg_apply(&why);
	}
	if (err) {
		*c = old;
		shell_error(sh, "refused: %s", why ? why : "value out of range");
		return err;
	}
	shell_print(sh, "%s = %ld", argv[1], v);
	return 0;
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
					     "<long_id|eui64> <text>: the same with QoS 1 (4.5f)",
					     cmd_send_q1, 3, 16),
			       SHELL_CMD_ARG(send-len, NULL, "<long_id|eui64> <n>: n generated octets",
					     cmd_send_len, 3, 0),
			       SHELL_CMD(cfg, NULL, "the configuration (C2) by key", cmd_cfg),
			       SHELL_CMD_ARG(set, NULL, "<key> <value>: change one key", cmd_set, 3, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mac, &mac_cmds, "OpenNR+ MAC FT (doc/stack/mac.org)", cmd_status);
