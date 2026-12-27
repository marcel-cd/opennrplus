// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The engine's state, shared by its files (not an interface). */

#ifndef ENG_PRIV_H_
#define ENG_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/config.h>
#include <onrp/node.h>
#include <onrp/sim.h>
#include <onrp/sim/node_env.h>

#define ENG_NODES  ONRP_SIM_MAX_NODES
#define ENG_NAME   12
#define ENG_KINDS  8
#define ENG_LAT    128         /* latencies kept per node: the last ones */
#define ENG_CHANS  12
#define ENG_GW_ID  0x00000001U /* the sink, as a gateway's radio has it */
#define ENG_NET_ID 0x00DECE01U
#define ENG_CELL   1677U       /* the carrier a radio comes up on, as the firmware's */

/* A kind of node: what it sends and gets, whether it sleeps (eng_conf.c). */
enum eng_link {
	ENG_LINK_LISTEN, /* may route: a slot every second, its receiver always on */
	ENG_LINK_SLOT,   /* a slot every second (the stack's default profile) */
	ENG_LINK_SLEEP,  /* a slot every 2.5 s, listening in every fourth */
};

struct eng_kind {
	bool used, sleepy;
	uint8_t link;       /* enum eng_link */
	char name[ENG_NAME];
	uint16_t size;      /* its report, octets */
	uint32_t every_ms;  /* ... and how often; 0: none */
	uint8_t qos;
	uint16_t down_size; /* a message from the backend to each such node */
	uint32_t down_ms;   /* ... and how often; 0: none */
};

#define ENG_SENT_RING 8U

/* What is measured per node since the last `mark` (eng_metrics.c). */
struct eng_meas {
	uint32_t sent, got, lost;   /* its reports: handed over, at the sink, given up */
	uint32_t seq0;              /* ... the first one's number */
	uint32_t fwd_lost0;         /* messages it dropped on the way, before the mark */
	uint32_t dl_sent, dl_got;   /* messages from the backend to it */
	uint32_t dup, dl_dup;       /* ... copies that came again: not counted as got */
	uint32_t refused;           /* reports its own buffers had no room for */
	uint32_t dl_refused;        /* ... and the sink's, for messages to it */
	uint32_t dl_lat_max, dl_lat_sum;
	uint32_t lat[ENG_LAT];      /* its reports' time on the way, ms */
	uint32_t lat_n;             /* how many were recorded in all */
	uint32_t link_losses;
	uint64_t unlinked;          /* ticks switched on without a link */
	uint64_t unlinked_from;     /* ... counting from here; 0: linked or off */
	struct onrp_sim_radio radio0; /* the radio's counters at the mark */
	uint32_t tbs0, retx0;       /* ... and the MAC's */
	uint32_t ra0, ra_noresp0;
};

/* The numbers of the reports (or the backend's messages) seen at their end:
 * the highest and the 63 before it, so a copy that comes again is known. */
struct eng_seen {
	uint32_t top;
	uint64_t bits; /* bit i: top - i seen */
	bool any;
};

struct eng_node {
	bool used, on, sink, sleepy, linked, routing, ever_linked;
	bool app;             /* runs the developer's app (eng_app.c) */
	char name[ENG_NAME];
	uint8_t kind;
	int ix; /* the simulator's node */
	int32_t x_mm, y_mm;
	uint32_t long_id;
	uint32_t parent; /* its Long RD ID, 0: none */
	int16_t rssi_dbm;
	uint16_t channel;
	struct onrp_node *dev; /* the node: own, or the app's once it set it up */
	struct onrp_node own;
	uint32_t seq, dl_seq, fwd; /* its reports' numbers, the backend's to it; passed on */
	uint64_t next_report, next_down; /* world ticks */
	uint64_t sent_at[ENG_SENT_RING]; /* its last reports, by number: when handed over */
	uint64_t since;       /* switched on, or the link lost */
	uint64_t first_link;  /* when it first had one, 0: never */
	int msg_handle;       /* a message of `send` on its way, 0: none */
	struct eng_seen up_seen, dl_seen; /* its reports at the sink, the backend's at it */
	struct eng_meas m;
};

/* What the current estimate assumes (eng_metrics.c); the developer's to
 * change (`power`). */
struct eng_power {
	uint32_t tx_ma, rx_ma;        /* while transmitting / receiving */
	uint32_t floor_on_ua;         /* between: the radio stays activated */
	uint32_t floor_off_ua;        /* ... or is switched off */
	uint32_t wake_ms, wake_ma;    /* what switching it on again costs */
	uint32_t battery_mah;         /* 0: no lifetime */
};

struct eng {
	struct onrp_sim w;
	struct eng_node node[ENG_NODES];
	int n;
	bool started, radio, log;
	struct eng_kind kind[ENG_KINDS];
	struct onrp_mac_cfg cfg;     /* the settings of the nodes added from now on */
	struct onrp_mac_fixed fixed;
	struct eng_power power;
	uint64_t mark;               /* the measurement began here */
	uint64_t formed;             /* every node switched on had a link, 0: not yet */
	struct {
		uint16_t ch;
		uint64_t ticks;      /* transmissions on it since the mark */
	} chan[ENG_CHANS];
	uint32_t delivered, lost;
};

extern struct eng eng;

/* World time in ms and in µs. */
uint32_t eng_ms(void);
uint64_t eng_us(uint64_t ticks);

/* eng_out.c: an event line; `out_q()` a string, quoted and escaped. */
void out_reset(void);
void out(const char *fmt, ...);
const char *out_q(const char *s);
uint32_t out_dropped(void);

/* eng_net.c */
void net_reset(uint64_t seed, unsigned int fading_db, unsigned int pl_exp_x10);
/* The same world anew, the settings and kinds kept; -EBUSY with nodes in it. */
int net_world(uint64_t seed, unsigned int fading_db, unsigned int pl_exp_x10);
struct eng_node *net_find(const char *name);
struct eng_node *net_by_id(uint32_t long_id);
const char *net_name(uint32_t long_id);
/* With settings the stack takes (conf_refused()): the world counts the
 * node first and cannot take it back. -ESTALE: a node before this one
 * failed after it was counted. */
int net_add(const char *name, int32_t x_mm, int32_t y_mm, bool sink, int kind, bool app);
/* The node n on nd's simulated device, with the network's keys. */
int net_attach(struct eng_node *nd, struct onrp_node *n, const struct onrp_node_cfg *nc);
int net_start(void);
int net_power(struct eng_node *nd, bool on);
int net_sleepy(struct eng_node *nd, bool on);
int net_move(struct eng_node *nd, int32_t x_mm, int32_t y_mm);
/* To a node's Long RD ID, ONRP_NODE_BACKEND or ONRP_NODE_BROADCAST; data:
 * the message's octets, NULL: the built-in one of len octets. */
int net_send(struct eng_node *from, uint32_t to, size_t len, bool q1, const uint8_t *data);
void net_run(uint32_t ms);
void net_state(void);
void net_status(struct eng_node *nd); /* its MAC's status, as `mac status` on a board */
int net_hops(const struct eng_node *nd); /* -1: no way to the sink */

/* eng_app.c, eng_app_hooks.c (the command line; a web page: eng_app_none.c):
 * the developer's app on a node — one copy of its library each. */
int app_load(const char *path);  /* the library of the nodes added with `app` */
int app_add(struct eng_node *nd); /* a copy of it for nd */
int app_power(struct eng_node *nd, bool on);
int app_input(struct eng_node *nd, const char *pin, int value);
void app_reset(void);             /* every copy unloaded, the library kept */
/* An app node's hooks from a queue, run at its wake-up with its work. */
void app_post(void *ctx, const struct onrp_node_evt *e);
void app_wake(void *user, int node);

/* eng_conf.c: kinds of nodes, settings, the airtime profiles, `power`. */
void conf_reset(void);
int conf_kind(int argc, char **argv);         /* kind <name> key=value ... */
int conf_kind_find(const char *name);         /* its index, -1 */
int conf_set(const char *key, const char *value);
/* Why the stack does not take the settings as they are now, NULL: it does. */
const char *conf_refused(void);
int conf_line(const char *line);              /* CONFIG_ONRP_...=value */
int conf_power(int argc, char **argv);

/* eng_traffic.c: the built-in apps' messages. */
size_t eng_payload(uint8_t *p, size_t len, bool report, uint32_t seq);
void traffic_tick(uint64_t now);
bool traffic_is_report(const uint8_t *data, size_t len, uint32_t *sent_ms);
/* A report's (a backend message's) first copy at its end; false: it came
 * again (a repeat after a lost acknowledgement), or its number is too old. */
bool traffic_first(struct eng_seen *s, const uint8_t *data);
/* Its reports of this measurement that count as sent: without those still
 * on their way — handed over less than a message's lifetime ago and not at
 * the sink yet. */
uint32_t traffic_sent(const struct eng_node *nd);

/* eng_hooks.c: the apps' hooks, the watchers of the air and of the log. */
extern const struct onrp_node_hooks eng_hooks;
void eng_watch(void);

/* eng_metrics.c */
void meas_mark(void);
void meas_latency(struct eng_node *src, uint32_t ms);
void meas_link(struct eng_node *nd, bool up, uint64_t now);
void meas_air(uint16_t ch, uint64_t ticks);
uint32_t meas_pct(const struct eng_node *nd, unsigned int pct); /* its latency, ms */
struct eng_cur {
	uint32_t tx_ms, rx_ms, wakes;
	uint32_t ua_on, ua_off; /* average µA: radio left activated / switched off between */
	uint32_t days_on, days_off;
};
void meas_current(const struct eng_node *nd, struct eng_cur *c);

/* eng_findings.c: one finding per kind of trouble (enum eng_rule), or one
 * of its own (find_say()); counted into *problems / *hints. */
enum eng_rule {
	R_NO_WAY, R_LOST, R_DROPPED, R_FULL, R_WEAK, R_RA, R_TRIES, R_BEHIND, R_SLOW, R_DL_SLOW,
	R_GW_FULL, R_N,
};
void find_begin(bool with_output, unsigned int *problems, unsigned int *hints);
void find_note(enum eng_rule r, const struct eng_node *nd, long v, bool more_is_worse);
void find_say(bool problem, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void find_end(void);

/* eng_report.c */
void report_all(void);
int report_expect(int argc, char **argv);

#endif /* ENG_PRIV_H_ */
