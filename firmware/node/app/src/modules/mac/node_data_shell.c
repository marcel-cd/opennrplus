// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac send`, `mac send-len`, `mac report` — application data to the
 * backend through DLC + CVG (node_data.h, 4.3a; the command tree is in
 * node_mac_shell.c). Up to 256 octets of payload, longer than one uplink
 * in CVG segments, one per UL occurrence.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include <onrp/net.h>
#include <tybus/tybus.h>

#include "events.h"
#include "node_data.h"
#include "node_mac.h"
#include "node_mac_shell.h"

/* The words joined by single spaces: the SDU. */
static size_t join(size_t argc, char **argv, uint8_t *out, size_t cap)
{
	size_t n = 0;

	for (size_t i = 1; i < argc; i++) {
		size_t l = strlen(argv[i]);

		if (i > 1 && n < cap) {
			out[n++] = ' ';
		}
		l = l < cap - n ? l : cap - n;
		memcpy(&out[n], argv[i], l);
		n += l;
	}
	return n;
}

/* Where `mac send` / `send-len` go: a pledge has the CoJP endpoint only
 * (4.3b; the join client of 5.2 will be its user). */
static uint16_t text_ep(void)
{
	return node_mac_pledge() ? ONRP_CVG_EP_COJP : ONRP_CVG_EP_APP;
}

/* The outcome of a node_data_send(). */
static int sent(const struct shell *sh, int h, size_t n, const char *what)
{
	if (h == -EAGAIN) {
		shell_error(sh, "not associated ('mac status')");
		return h;
	}
	if (h == -EMSGSIZE) {
		shell_error(sh, "%u octets, at most %u (the reassembly buffer)", (unsigned int)n,
			    (unsigned int)node_data_max());
		return h;
	}
	if (h == -ENOBUFS) {
		shell_error(sh, "%u messages waiting already — later", ONRP_NET_TX_BUFS);
		return h;
	}
	if (h == -EPERM) {
		shell_error(sh, "a pledge sends on the CoJP endpoint only (join link)");
		return h;
	}
	if (h < 0) {
		shell_error(sh, "error %d", h);
		return h;
	}
	shell_print(sh, "data %d: %s, %u octets, %s endpoint 0x%04x, from the next UL "
			"occurrence on", h, what, (unsigned int)n,
		    node_mac_pledge() ? "CoJP (pledge)" : "application", text_ep());
	return 0;
}

static uint8_t sdu[ONRP_NET_SDU_MAX + 1]; /* the shell's thread only */

int node_mac_cmd_send(const struct shell *sh, size_t argc, char **argv)
{
	size_t n = join(argc, argv, sdu, sizeof(sdu));

	return sent(sh, node_data_send(text_ep(), ONRP_NODE_QOS_0, sdu, n), n, "text");
}

/* The same with QoS 1 (plan 4.5f): repeated until the gateway confirmed. */
int node_mac_cmd_send_q1(const struct shell *sh, size_t argc, char **argv)
{
	size_t n = join(argc, argv, sdu, sizeof(sdu));

	return sent(sh, node_data_send(ONRP_CVG_EP_APP, ONRP_NODE_QOS_1, sdu, n), n, "text, QoS 1");
}

int node_mac_cmd_send_len(const struct shell *sh, size_t argc, char **argv)
{
	char *end;
	unsigned long n = strtoul(argv[1], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[1] == '\0' || *end != '\0' || n == 0 || n > sizeof(sdu)) {
		shell_error(sh, "1 .. %u octets", (unsigned int)node_data_max());
		return -EINVAL;
	}
	/* "0123456789abcdef…": the receiver sees where a segment went missing. */
	for (unsigned long i = 0; i < n; i++) {
		sdu[i] = (uint8_t)"0123456789abcdef"[i % 16U];
	}
	return sent(sh, node_data_send(text_ep(), ONRP_NODE_QOS_0, sdu, n), n, "generated");
}

int node_mac_cmd_report(const struct shell *sh, size_t argc, char **argv)
{
	size_t n;
	int h;

	h = node_report_send(argc > 1 ? strtoul(argv[1], NULL, 0) : 0U, &n);
	if (h == -EINVAL) {
		shell_error(sh, "a padded report: 40 .. %u octets", (unsigned int)ONRP_NET_SDU_MAX);
		return h;
	}
	return sent(sh, h, n, argc > 1 ? "OnrpStatusReport Envelope, padded" : "OnrpStatusReport Envelope");
}

/* As a short press of the button (bench: an event without hands, 4.5f). */
int node_mac_cmd_event(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	tyBusPublish(APP_EVENT_BUTTON, NULL, 0);
	shell_print(sh, "a button press: through the events' outbox while joined");
	return 0;
}
