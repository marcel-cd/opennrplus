// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   dev_shell_net.c
 * @brief  Dev shell: the network the gateway runs — DEV ONLY.
 *
 *   net          its role, Network ID, Key Index, a key change's phase,
 *                the settings' version, the nodes, the backup's state
 *   net rekey    start a key change (the owner; K2)
 */
#include "sdkconfig.h"

#if defined(CONFIG_ONRP_DEV_SHELL)

#include "dev_shell_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "modules/backup/backup.h"
#include "modules/join_server/join_registry.h"
#include "modules/net_config/net_config.h"
#include "modules/net_config/rekey_step.h"

static const char *const PHASE[] = {"none", "handing out the next keys",
				    "sealing with the new keys, opening the old"};

static const char NO_CLOUD[] =
	"  no node gets new keys without it, and a removed node still has the network's: the\n"
	"  change goes on by itself once the connection is back. A cloud that does not come\n"
	"  back: `cloud forget`, then it goes on at once";
static const char NO_FOLLOWER[] =
	"  its nodes would not get the new keys: the change goes on by itself once it is\n"
	"  connected again. If it is gone for good, remove it in the cloud";

/* What a person can do about it. */
static void advise(uint8_t waits_for)
{
	if (waits_for == REKEY_WAIT_CLOUD || waits_for == REKEY_WAIT_FOLLOWERS) {
		printf("%s\n", waits_for == REKEY_WAIT_CLOUD ? NO_CLOUD : NO_FOLLOWER);
	}
}

static int status(void)
{
	net_config_net_t n;
	net_config_keys_t k;
	net_config_rekey_t r;
	uint32_t unsaved = 0;
	bool saved = backup_unsaved(&unsaved);
	net_config_mac_t *m = malloc(sizeof(*m));
	uint32_t settings_v = m != NULL && net_config_mac_get(m) ? m->version : 0u;

	free(m);
	if (!net_config_net_get(&n)) {
		printf("no network stored\n");
		return 1;
	}
	net_config_keys_get(&k);
	net_config_rekey_get(&r);
	printf("%s; Network ID 0x%08x, sink 0x%08x, channel %u\n",
	       net_config_role() == NET_CONFIG_OWNER ? "runs its own network"
						     : "follows another gateway's network",
	       (unsigned)n.network_id, (unsigned)n.sink_long_rd_id, (unsigned)n.channel);
	printf("Key Index %u", (unsigned)k.seal_index);
	if (k.other_index != NET_CONFIG_KEY_NONE) {
		printf(", second pair %u", (unsigned)k.other_index);
	}
	printf("; key change: %s", r.phase <= REKEY_GRACE ? PHASE[r.phase] : "?");
	if (r.phase != REKEY_NONE) {
		printf(" for %u s (%s)", (unsigned)r.age_s, r.reason);
	}
	printf("\n");
	if (r.waiting) {
		printf("a key change waits (%s): %s\n", r.waiting_reason,
		       rekey_waits_str((rekey_wait_t)r.waits_for));
	}
	if (r.stands_for != REKEY_GO) {
		printf("the key change stands still: %s\n",
		       rekey_waits_str((rekey_wait_t)r.stands_for));
	}
	advise(r.stands_for != REKEY_GO ? r.stands_for : r.waiting ? r.waits_for : REKEY_GO);
	printf("settings v%u, key change requests taken %u, followers %u (%u away)\n",
	       (unsigned)settings_v, (unsigned)r.requests, (unsigned)r.followers,
	       (unsigned)r.followers_away);
	printf("%u node(s); backup: %s", join_registry_count(),
	       saved ? "" : "none downloaded yet\n");
	if (saved) {
		printf("%u change(s) since the last download\n", (unsigned)unsaved);
	}
	memset(&n, 0, sizeof(n));
	memset(&k, 0, sizeof(k));
	return 0;
}

static int cmd_net(int argc, char **argv)
{
	if (argc == 1) {
		return status();
	}
	if (argc == 2 && strcmp(argv[1], "rekey") == 0) {
		esp_err_t err = net_config_rekey_start("asked for in the shell");

		if (err == ESP_ERR_NOT_FINISHED) {
			net_config_rekey_t r;

			net_config_rekey_get(&r);
			printf("net rekey: waits, %s\n", rekey_waits_str((rekey_wait_t)r.waits_for));
			advise(r.waits_for);
			return 0;
		}
		printf("net rekey: %s\n", err == ESP_OK ? "started"
				  : err == ESP_ERR_INVALID_STATE ? "a follower: the owner changes the keys"
								 : esp_err_to_name(err));
		return err == ESP_OK ? 0 : 1;
	}
	printf("usage: net [rekey]\n");
	return 1;
}

void dev_shell_net_register(void)
{
	static const esp_console_cmd_t cmds[] = {
		{.command = "net",
		 .help = "the network: net | net rekey (start a key change)",
		 .hint = "[rekey]",
		 .func = cmd_net},
	};
	dev_shell_register(cmds, sizeof(cmds) / sizeof(cmds[0]));
}

#endif /* CONFIG_ONRP_DEV_SHELL */
