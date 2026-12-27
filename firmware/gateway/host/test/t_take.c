// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/net_config/net_config_take.c: what a gateway takes of its
 * cloud's NetworkConfig as a follower, or in a dead gateway's place
 * (doc/architecture.org J3). A gateway with nodes keeps the network it
 * runs, its own or one it follows: a message that names another network
 * changes nothing, and the new keys of the network it runs still reach
 * it. Fields that are no usable network change nothing either. */

#include <string.h>

#include "check.h"

#include "modules/join_server/join_registry.h"
#include "modules/net_config/net_config.h"
#include "modules/net_config/net_config_priv.h"
#include "modules/net_config/net_config_take.h"

#define RUNS    0x5C3A91E7u /* the network the gateway runs */
#define OTHER   0x7B0412C5u
#define CHANNEL 1671u       /* the settings file's */

/* ---- The world around the tested file ---------------------------------- */

static struct world {
	net_config_role_t role;
	unsigned int nodes;
	net_config_net_t net;
	net_config_join_t join;
	net_config_keys_t keys;
	uint32_t settings;                 /* the version of the stored ones */
	unsigned int sets, adopts, owners; /* what a message changed */
} W, s_was;

/* A gateway that runs the network RUNS in this role, with this many nodes
 * in its registry. */
static void gateway(net_config_role_t role, unsigned int nodes)
{
	memset(&W, 0, sizeof(W));
	W.role = role;
	W.nodes = nodes;
	W.net = (net_config_net_t){.network_id = RUNS, .sink_long_rd_id = 1, .channel = 1700};
	memset(W.net.key_cipher, 0x11, sizeof(W.net.key_cipher));
	memset(W.net.key_integrity, 0x22, sizeof(W.net.key_integrity));
	W.join = (net_config_join_t){.long_first = 0x0100, .long_last = 0x01FF};
	W.keys.other_index = NET_CONFIG_KEY_NONE;
	memcpy(&s_was, &W, sizeof(W));
}

/* Nothing of the gateway's network, its role or its settings changed. */
static bool kept(void)
{
	return memcmp(&W, &s_was, sizeof(W)) == 0;
}

unsigned int join_registry_count(void) { return W.nodes; }
void net_config_lock(void) {}
void net_config_unlock(void) {}
net_config_role_t net_config_role(void) { return W.role; }
uint32_t net_config_mac_version(const net_config_mac_t *m) { return 7; }

/* The settings and the requests, as an owner takes them: counted. */
void net_config_take_owner(const onrp_cloud_NetworkConfig *nc, net_config_mac_t *mac)
{
	W.owners++;
}

esp_err_t net_config_role_set(net_config_role_t role)
{
	W.role = role;
	return ESP_OK;
}

bool net_config_net_get(net_config_net_t *out)
{
	*out = W.net;
	return true;
}

void net_config_cfg_initial(struct onrp_mac_cfg *c)
{
	memset(c, 0, sizeof(*c));
	c->radio.channel = CHANNEL;
}

esp_err_t net_config_set(const net_config_net_t *net, const net_config_mac_t *mac,
			 const net_config_join_t *join, const net_config_keys_t *keys)
{
	W.net = *net;
	W.join = *join;
	W.keys = *keys;
	W.settings = mac->version;
	W.sets++;
	return ESP_OK;
}

/* As the firmware's (net_config.h): never at a gateway with nodes. */
esp_err_t net_config_adopt(const net_config_adopt_t *a, const char *why)
{
	if (W.nodes > 0u) {
		return ESP_ERR_INVALID_STATE;
	}
	W.net.network_id = a->network_id;
	W.net.sink_long_rd_id = a->sink_long_rd_id;
	memcpy(W.net.key_cipher, a->key_cipher, sizeof(W.net.key_cipher));
	memcpy(W.net.key_integrity, a->key_integrity, sizeof(W.net.key_integrity));
	W.keys = a->keys;
	W.role = NET_CONFIG_OWNER;
	W.adopts++;
	return ESP_OK;
}

/* ---- The tests ---------------------------------------------------------- */

/* A whole network from the cloud: this Network ID, keys of this octet. */
static onrp_cloud_NetworkConfig network(uint32_t id, uint8_t key)
{
	onrp_cloud_NetworkConfig nc = onrp_cloud_NetworkConfig_init_zero;

	nc.version = 9;
	nc.network_id = id;
	nc.sink_long_rd_id = 2;
	memset(nc.mac_cipher_key, key, sizeof(nc.mac_cipher_key));
	memset(nc.mac_integrity_key, key + 1, sizeof(nc.mac_integrity_key));
	nc.join_key.size = NET_CONFIG_JOIN_KEY_LEN;
	memset(nc.join_key.bytes, 0x4A, NET_CONFIG_JOIN_KEY_LEN);
	nc.long_rd_first = 0x0300;
	nc.long_rd_last = 0x03FF;
	nc.report_interval_s = 600;
	return nc;
}

/* The message arrives with the role FOLLOWER, or RESTORE. */
static void follow(const onrp_cloud_NetworkConfig *nc)
{
	net_config_mac_t mac = {0};

	net_config_take_follower(nc, &mac);
}

static void restore(const onrp_cloud_NetworkConfig *nc)
{
	net_config_mac_t mac = {0};

	net_config_take_restore(nc, &mac);
}

/* The gateway runs this network now, as network() made it. */
static bool runs(uint32_t id, uint8_t key)
{
	uint8_t c[NET_CONFIG_KEY_LEN], i[NET_CONFIG_KEY_LEN];

	memset(c, key, sizeof(c));
	memset(i, key + 1, sizeof(i));
	return W.net.network_id == id && W.net.sink_long_rd_id == 2 &&
	       memcmp(W.net.key_cipher, c, sizeof(c)) == 0 &&
	       memcmp(W.net.key_integrity, i, sizeof(i)) == 0;
}

/* Fields that are no usable network (net_config_take.h), one at a time. */
static void no_network(void)
{
	onrp_cloud_NetworkConfig bad[16];
	unsigned int n = 0;

	for (unsigned int i = 0; i < 16; i++) {
		bad[i] = network(OTHER, 0x31);
	}
	bad[n++].network_id = 0x7B041200u; /* TS 103 636-4 4.2.3.1: its 8 LSB zero */
	bad[n++].network_id = 0x000000C5u; /* its 24 MSB zero */
	bad[n++].sink_long_rd_id = 0;
	bad[n++].sink_long_rd_id = 0xFFFFFFFEu; /* 4.2.3.2: reserved */
	bad[n].has_channel = true;
	bad[n++].channel = 0x10000u;
	memset(bad[n++].mac_cipher_key, 0, NET_CONFIG_KEY_LEN);
	memset(bad[n++].mac_integrity_key, 0, NET_CONFIG_KEY_LEN);
	bad[n++].long_rd_first = 0x0400;  /* above its last */
	bad[n++].long_rd_last = 0xF000;   /* above the nodes' IDs */
	bad[n++].long_rd_first = 0;       /* a last without a first */
	bad[n++].join_key.size = NET_CONFIG_JOIN_KEY_LEN - 1;
	bad[n++].key_index = 4;
	bad[n].has_other_key = true;      /* a second pair without keys */
	bad[n++].other_key.index = 1;
	bad[n].has_other_key = true;      /* a second pair under the first one's index */
	memset(bad[n].other_key.cipher_key, 0x61, NET_CONFIG_KEY_LEN);
	memset(bad[n++].other_key.integrity_key, 0x62, NET_CONFIG_KEY_LEN);
	for (unsigned int i = 0; i < n; i++) {
		gateway(NET_CONFIG_OWNER, 0);
		follow(&bad[i]);
		CHECK(kept());
		restore(&bad[i]);
		CHECK(kept());
	}
	CHECK(n == 14);
}

int main(void)
{
	onrp_cloud_NetworkConfig nc;

	CASE("a gateway without nodes follows another gateway's network: every field");
	gateway(NET_CONFIG_OWNER, 0);
	nc = network(OTHER, 0x31);
	follow(&nc);
	CHECK(W.sets == 1 && W.role == NET_CONFIG_FOLLOWER && runs(OTHER, 0x31));
	CHECK(W.net.channel == CHANNEL); /* none from the cloud */
	CHECK(W.join.has_key && W.join.long_first == 0x0300 && W.join.long_last == 0x03FF);
	CHECK(W.join.report_interval_s == 600 && W.settings == 7);
	CHECK(W.keys.seal_index == 0 && W.keys.other_index == NET_CONFIG_KEY_NONE);

	CASE("its own network with nodes: a message to follow another network changes nothing");
	gateway(NET_CONFIG_OWNER, 3);
	follow(&nc);
	CHECK(kept());

	CASE("a follower with nodes: a message to follow another network changes nothing");
	gateway(NET_CONFIG_FOLLOWER, 3);
	follow(&nc);
	CHECK(kept());
	gateway(NET_CONFIG_FOLLOWER, 1);
	follow(&nc);
	CHECK(kept());

	CASE("it still takes the new keys of the network it follows, with its nodes");
	gateway(NET_CONFIG_FOLLOWER, 3);
	nc = network(RUNS, 0x51);
	nc.key_index = 1;
	nc.has_other_key = true; /* the grace: the pair from before */
	memset(nc.other_key.cipher_key, 0x11, NET_CONFIG_KEY_LEN);
	memset(nc.other_key.integrity_key, 0x22, NET_CONFIG_KEY_LEN);
	follow(&nc);
	CHECK(W.sets == 1 && W.role == NET_CONFIG_FOLLOWER && runs(RUNS, 0x51));
	CHECK(W.keys.seal_index == 1 && W.keys.other_index == 0);

	CASE("a follower without nodes follows another network");
	gateway(NET_CONFIG_FOLLOWER, 0);
	nc = network(OTHER, 0x31);
	follow(&nc);
	CHECK(W.sets == 1 && W.role == NET_CONFIG_FOLLOWER && runs(OTHER, 0x31));

	CASE("fields that are no usable network change nothing");
	no_network();

	CASE("a dead gateway's network at a gateway without nodes: its own, then the settings");
	gateway(NET_CONFIG_OWNER, 0);
	restore(&nc);
	CHECK(W.adopts == 1 && W.owners == 1 && W.role == NET_CONFIG_OWNER && runs(OTHER, 0x31));

	CASE("a dead gateway's network at a gateway with nodes changes nothing");
	gateway(NET_CONFIG_OWNER, 1);
	restore(&nc);
	CHECK(kept());
	gateway(NET_CONFIG_FOLLOWER, 1);
	restore(&nc);
	CHECK(kept());

	CASE("a dead gateway's network without its join key changes nothing");
	gateway(NET_CONFIG_OWNER, 0);
	nc.join_key.size = 0;
	restore(&nc);
	CHECK(kept());

	CASE("the network it took over already: only the settings, as an owner's");
	gateway(NET_CONFIG_OWNER, 3);
	nc = network(RUNS, 0x51);
	restore(&nc);
	CHECK(W.owners == 1 && W.adopts == 0 && W.sets == 0);
	CHECK(memcmp(&W.net, &s_was.net, sizeof(W.net)) == 0);

	return t_result("t_take");
}
