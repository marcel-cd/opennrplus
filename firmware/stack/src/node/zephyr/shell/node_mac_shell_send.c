// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac send`, `mac send-q1`, `mac send-len` — a message to the backend by
 * hand, on the app's own endpoint (ONRP_NODE_ENDPOINT_APP), as the app's
 * onrp_node_send(): up to ONRP_NET_SDU_MAX bytes, longer than one uplink in
 * CVG segments. `mac send-to`, `send-to-q1`: to another node by its Long
 * RD ID, or to all (rule D2).
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/net.h>
#include <onrp/node_adv.h>

#include "node_shell_priv.h"

static uint8_t sdu[ONRP_NET_SDU_MAX + 1]; /* the shell's thread only */

/* The words from `first` on joined by single spaces: the message. */
static size_t join_from(size_t first, size_t argc, char **argv)
{
	size_t n = 0;

	for (size_t i = first; i < argc; i++) {
		size_t l = strlen(argv[i]);

		if (i > first && n < sizeof(sdu)) {
			sdu[n++] = ' ';
		}
		l = MIN(l, sizeof(sdu) - n);
		memcpy(&sdu[n], argv[i], l);
		n += l;
	}
	return n;
}

static size_t sdu_max(void)
{
	struct onrp_node *n = node_zephyr_node();
	size_t m;

	onrp_node_lock(n);
	m = onrp_net_payload_max(onrp_node_net(n), ONRP_NODE_BACKEND, ONRP_NODE_ENDPOINT_APP);
	onrp_node_unlock(n);
	return m;
}

static size_t join(size_t argc, char **argv)
{
	return join_from(1, argc, argv);
}

static int send_to(const struct shell *sh, uint32_t to, enum onrp_node_qos qos, size_t n,
		   const char *what)
{
	int h = onrp_node_send(node_zephyr_node(), to, ONRP_NODE_ENDPOINT_APP, qos, sdu, n);

	if (h == -EAGAIN) {
		shell_error(sh, "no link ('mac status')");
	} else if (h == -EMSGSIZE) {
		shell_error(sh, "%u bytes, at most %u", (unsigned int)n, (unsigned int)sdu_max());
	} else if (h == -ENOBUFS) {
		shell_error(sh, "%u messages waiting already — later", ONRP_NET_TX_BUFS);
	} else if (h == -ENOTSUP) {
		shell_error(sh, "the app has not the app's own endpoint");
	} else if (h == -EINVAL && to != ONRP_NODE_BACKEND) {
		shell_error(sh, "not to itself, nor to all with QoS 1");
	} else if (h < 0) {
		shell_error(sh, "error %d", h);
	} else {
		shell_print(sh, "data %d: %s, %u bytes, from the next uplink on", h, what,
			    (unsigned int)n);
	}
	return h < 0 ? h : 0;
}

static int send(const struct shell *sh, enum onrp_node_qos qos, size_t n, const char *what)
{
	return send_to(sh, ONRP_NODE_BACKEND, qos, n, what);
}

/* <long_id|all> <text>: another node's Long RD ID (0x… or decimal). */
static int cmd_to(const struct shell *sh, size_t argc, char **argv, enum onrp_node_qos qos)
{
	char *end;
	unsigned long id = strtoul(argv[1], &end, 0);

	if (strcmp(argv[1], "all") == 0) {
		id = ONRP_NODE_BROADCAST;
	} else if (*argv[1] == '\0' || *end != '\0' || id == 0 || id >= ONRP_NODE_BACKEND) {
		shell_error(sh, "a node's Long RD ID (as 'mac status' shows it first), or all");
		return -EINVAL;
	}
	return send_to(sh, (uint32_t)id, qos, join_from(2, argc, argv),
		       id == ONRP_NODE_BROADCAST ? "text to all" : "text to that node");
}

int node_sh_cmd_send_to(const struct shell *sh, size_t argc, char **argv)
{
	return cmd_to(sh, argc, argv, ONRP_NODE_QOS_0);
}

/* Delivered once that node confirmed it. */
int node_sh_cmd_send_to_q1(const struct shell *sh, size_t argc, char **argv)
{
	return cmd_to(sh, argc, argv, ONRP_NODE_QOS_1);
}

int node_sh_cmd_send(const struct shell *sh, size_t argc, char **argv)
{
	return send(sh, ONRP_NODE_QOS_0, join(argc, argv), "text");
}

/* Repeated until the gateway confirmed. */
int node_sh_cmd_send_q1(const struct shell *sh, size_t argc, char **argv)
{
	return send(sh, ONRP_NODE_QOS_1, join(argc, argv), "text, QoS 1");
}

int node_sh_cmd_send_len(const struct shell *sh, size_t argc, char **argv)
{
	char *end;
	unsigned long n = strtoul(argv[1], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[1] == '\0' || *end != '\0' || n == 0 || n > sizeof(sdu)) {
		shell_error(sh, "1 .. %u bytes", (unsigned int)sdu_max());
		return -EINVAL;
	}
	/* "0123456789abcdef…": the receiver sees where a segment went missing. */
	for (unsigned long i = 0; i < n; i++) {
		sdu[i] = (uint8_t)"0123456789abcdef"[i % 16U];
	}
	return send(sh, ONRP_NODE_QOS_0, n, "generated");
}
