// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Dev shell: the join server — DEV ONLY (release builds open joining by
 * the gateway's button, and are run from the cloud).
 *
 *   join                   status: the network's join key, the window, sessions
 *   join open [s]          joining open for one node (Local, J2), join.window_s
 *   join close             both windows, Local and Remote
 *   join nodes             the registry
 *   join remove <eui64>    a node out of the registry (the network's keys change, K2)
 *   join log               what the join server decided
 */

#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dev_shell_priv.h"
#include "join_log.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_server.h"

static const char *const HOW[] = {"?", "Local", "Remote", "Known", "Cloud"};

static bool parse_eui64(const char *s, uint8_t out[8])
{
	if (strlen(s) != 16U) {
		return false;
	}
	for (int i = 0; i < 8; i++) {
		char byte[3] = {s[2 * i], s[2 * i + 1], '\0'};
		char *end;

		out[i] = (uint8_t)strtoul(byte, &end, 16);
		if (*end != '\0') {
			return false;
		}
	}
	return true;
}

static bool print_node(const join_registry_entry_t *e, void *user)
{
	char eui[17];

	(void)user;
	join_eui64_str(e->eui64, eui);
	printf("%s  Long RD ID 0x%04x  hw %u  %-6s key ", eui, (unsigned int)e->long_rd_id,
	       (unsigned int)e->hw_model, e->how < 5U ? HOW[e->how] : "?");
	for (size_t i = 0; i < sizeof(e->fp); i++) {
		printf("%02x", e->fp[i]);
	}
	printf("\n");
	return true;
}

static void print_removed(const uint8_t eui64[8], uint32_t long_rd_id, void *user)
{
	char eui[17];

	(void)user;
	join_eui64_str(eui64, eui);
	printf("%s  Long RD ID 0x%04x  removed here, kept out; the cloud does not know yet\n", eui,
	       (unsigned int)long_rd_id);
}

static bool print_log(const join_log_entry_t *e, uint32_t seq, void *user)
{
	static const uint8_t zero[8];
	char eui[17] = "-";

	(void)user;
	printf("%4u ", (unsigned int)seq);
	if (memcmp(e->eui64, zero, 8) != 0) {
		join_eui64_str(e->eui64, eui);
	}
	printf("%10u%s  %-13s %-16s", (unsigned int)e->t, e->t < 1000000000U ? " (uptime)" : "",
	       join_log_event_str(e->event), eui);
	if (e->event == JOIN_LOG_REFUSED) {
		printf("  %s", join_log_why_str(e->detail));
	} else if (e->event == JOIN_LOG_ADMITTED) {
		printf("  %s", e->detail > 0 && e->detail < 4 ? HOW[e->detail] : "?");
	} else if (e->event != JOIN_LOG_REJOINED && e->event != JOIN_LOG_REMOVED) {
		printf("  %d", e->detail);
	}
	printf("\n");
	return true;
}

static int status(void)
{
	join_server_status_t st;

	join_server_status(&st);
	printf("join server: the network's join key %s\n", st.key_fp);
	if (st.window_left_s > 0U) {
		printf("joining open for one node (Local), %u s left\n",
		       (unsigned int)st.window_left_s);
	}
	if (st.remote_left_s == 0xFFFFFFFFU) {
		printf("joining open for the operator's approval (Remote) until closed\n");
	} else if (st.remote_left_s > 0U) {
		printf("joining open for the operator's approval (Remote), %u s left\n",
		       (unsigned int)st.remote_left_s);
	}
	if (st.window_left_s == 0U && st.remote_left_s == 0U) {
		printf("joining closed\n");
	}
	printf("%u pledge(s) joining, %u node(s) registered, %u answers since boot\n",
	       st.sessions, st.nodes, (unsigned int)st.answers);
	printf("join task stack never used %u B; heap %u B free, lowest %u B\n",
	       (unsigned int)st.stack_left, (unsigned int)st.heap_free,
	       (unsigned int)st.heap_lowest);
	return 0;
}

static int remove_node(const char *arg)
{
	uint8_t eui[8];

	if (!parse_eui64(arg, eui)) {
		printf("usage: join remove <eui64, 16 hex digits>\n");
		return 1;
	}
	esp_err_t err = join_remove(eui, JOIN_REMOVED_HERE);

	if (err != ESP_OK) {
		printf("join remove: %s\n",
		       err == ESP_ERR_NOT_FOUND ? "not registered"
		       : err == ESP_ERR_NO_MEM	? "not removed: the cloud has not been told of too "
						  "many others (join nodes)"
						: esp_err_to_name(err));
		return 1;
	}
	printf("%s removed (it keeps the network keys until they change: net)\n", arg);
	return 0;
}

static int cmd_join(int argc, char **argv)
{
	if (argc == 1) {
		return status();
	}
	if (strcmp(argv[1], "open") == 0 && argc <= 3) {
		join_server_open(argc == 3 ? (uint32_t)strtoul(argv[2], NULL, 10) : 0U);
		return status();
	}
	if (strcmp(argv[1], "close") == 0 && argc == 2) {
		join_server_close();
		return status();
	}
	if (strcmp(argv[1], "nodes") == 0 && argc == 2) {
		join_registry_iter(print_node, NULL);
		printf("%u node(s)\n", join_registry_count());
		join_removed_iter(print_removed, NULL);
		return 0;
	}
	if (strcmp(argv[1], "remove") == 0 && argc == 3) {
		return remove_node(argv[2]);
	}
	if (strcmp(argv[1], "log") == 0 && argc == 2) {
		join_log_iter(print_log, NULL);
		return 0;
	}
	printf("usage: join [open [s] | close | nodes | remove <eui64> | log]\n");
	return 1;
}

void join_shell_register(void)
{
	static const esp_console_cmd_t cmds[] = {
		{.command = "join",
		 .help = "join server: join | join open [s] | join close | join nodes | "
			 "join remove <eui64> | join log",
		 .hint = "[open [s]|close|nodes|remove <eui64>|log]",
		 .func = cmd_join},
	};
	dev_shell_register(cmds, sizeof(cmds) / sizeof(cmds[0]));
}

#endif /* CONFIG_ONRP_DEV_SHELL */
