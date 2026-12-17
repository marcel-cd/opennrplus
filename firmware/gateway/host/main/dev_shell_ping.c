// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell_ping.c
 * @brief  Dev shell: ping <addr> [count] [interval_ms] [timeout_ms] — DEV ONLY.
 */
#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#include "dev_shell_priv.h"

#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"

#include <stdio.h>
#include <stdlib.h>

static void ping_on_success(esp_ping_handle_t hdl, void *args)
{
	(void)args;
	uint32_t seqno   = 0;
	uint32_t bytes   = 0;
	uint32_t elapsed = 0;
	uint8_t  ttl     = 0;
	ip_addr_t target = {0};
	esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO,   &seqno,   sizeof(seqno));
	esp_ping_get_profile(hdl, ESP_PING_PROF_SIZE,    &bytes,   sizeof(bytes));
	esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &elapsed, sizeof(elapsed));
	esp_ping_get_profile(hdl, ESP_PING_PROF_TTL,     &ttl,     sizeof(ttl));
	esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR,  &target,  sizeof(target));
	char buf[48];
	ipaddr_ntoa_r(&target, buf, sizeof(buf));
	printf("  %u bytes from %s icmp_seq=%u ttl=%u time=%u ms\n",
	       (unsigned)bytes, buf, (unsigned)seqno, (unsigned)ttl,
	       (unsigned)elapsed);
}

static void ping_on_timeout(esp_ping_handle_t hdl, void *args)
{
	(void)args;
	uint32_t seqno   = 0;
	ip_addr_t target = {0};
	esp_ping_get_profile(hdl, ESP_PING_PROF_SEQNO,  &seqno,  sizeof(seqno));
	esp_ping_get_profile(hdl, ESP_PING_PROF_IPADDR, &target, sizeof(target));
	char buf[48];
	ipaddr_ntoa_r(&target, buf, sizeof(buf));
	printf("  request timeout for icmp_seq=%u (target %s)\n",
	       (unsigned)seqno, buf);
}

static void ping_on_end(esp_ping_handle_t hdl, void *args)
{
	(void)args;
	uint32_t requested = 0;
	uint32_t received  = 0;
	uint32_t duration  = 0;
	esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST,  &requested, sizeof(requested));
	esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY,    &received,  sizeof(received));
	esp_ping_get_profile(hdl, ESP_PING_PROF_DURATION, &duration,  sizeof(duration));
	printf("--- ping statistics ---\n");
	printf("  %u packets transmitted, %u received, %u%% packet loss, time %u ms\n",
	       (unsigned)requested, (unsigned)received,
	       (requested == 0) ? 0u
	                        : (unsigned)((requested - received) * 100u / requested),
	       (unsigned)duration);
	esp_ping_stop(hdl);
	esp_ping_delete_session(hdl);
}

static int cmd_ping(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: ping <ipv4-or-ipv6-address> [count] [interval_ms] [timeout_ms]\n");
		return 1;
	}
	ip_addr_t target = {0};
	if (!ipaddr_aton(argv[1], &target)) {
		printf("bad address: %s\n", argv[1]);
		return 1;
	}

	/* Defaults: 4 pings, 5 s interval, 4 s timeout. The wide interval is
	 * because esp_ping_sock matches replies only against the most
	 * recently sent seqno, so the next send must not race ahead of an
	 * in-flight reply. */
	esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
	cfg.target_addr = target;
	cfg.count       = (argc >= 3) ? (uint32_t)strtoul(argv[2], NULL, 10) : 4u;
	cfg.interval_ms = (argc >= 4) ? (uint32_t)strtoul(argv[3], NULL, 10) : 5000u;
	cfg.timeout_ms  = (argc >= 5) ? (uint32_t)strtoul(argv[4], NULL, 10) : 4000u;
	cfg.data_size   = 32;
	/* The default esp_ping task priority (2) is easily starved; above
	 * the common system tasks recvfrom drains the raw socket promptly. */
	cfg.task_prio = 8;

	esp_ping_callbacks_t cbs = {
		.on_ping_success = ping_on_success,
		.on_ping_timeout = ping_on_timeout,
		.on_ping_end     = ping_on_end,
	};

	esp_ping_handle_t hdl = NULL;
	esp_err_t err = esp_ping_new_session(&cfg, &cbs, &hdl);
	if (err != ESP_OK) {
		printf("esp_ping_new_session: %s\n", esp_err_to_name(err));
		return 1;
	}
	err = esp_ping_start(hdl);
	if (err != ESP_OK) {
		printf("esp_ping_start: %s\n", esp_err_to_name(err));
		esp_ping_delete_session(hdl);
		return 1;
	}
	printf("ping %s (%u packets)…\n", argv[1], (unsigned)cfg.count);
	return 0;
}

void dev_shell_ping_register(void)
{
	static const esp_console_cmd_t cmds[] = {
		{ .command = "ping",
		  .help    = "ping <ipv4-or-ipv6-addr> [count]  (default count=4)",
		  .hint    = "<address> [count]",
		  .func    = cmd_ping },
	};
	dev_shell_register(cmds, sizeof(cmds) / sizeof(cmds[0]));
}

#endif /* CONFIG_ONRP_DEV_SHELL */
