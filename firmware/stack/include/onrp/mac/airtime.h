// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Airtime profiles (doc/architecture.org "Airtime rules"). The
 * network decides which airtime a
 * node's link gets — the FT, with the network app's code (the gateway) —
 * and the node follows (TS 103 636-4 5.8.5: the FT allocates). Plain C.
 *
 *  - A link in the standard's terms: the Repetition and Length of its
 *    Resource Allocation (6.4.3.3), or none — random access only (5.3) —
 *    plus what the standard leaves to the implementation: the node
 *    listens in every n-th allocation; its receiver is always on.
 *  - A profile: a name, a label for the UI and its link. The fields named
 *    in `tunable` are configuration (C2), keys "airtime.<name>.<field>";
 *    the stack derives the keys, their hashes and ranges.
 *  - The stack has one profile, `default`. The app registers its own and
 *    a selector: the node's facts -> a profile; NULL: default.
 *  - The FT sends the link in the Association Response: the Resource
 *    Allocation IE and the OpenNR+ airtime IE (<onrp/mac/ie.h>).
 * Registration is not thread-safe: at start-up, before a MAC starts.
 */

#ifndef ONRP_MAC_AIRTIME_H_
#define ONRP_MAC_AIRTIME_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_AIRTIME_PROFILES_MAX 8U  /* registered at once, default included */
#define ONRP_AIRTIME_NAME_MAX     15U /* [a-z0-9_] */
#define ONRP_AIRTIME_LABEL_MAX    31U
#define ONRP_AIRTIME_KEY_MAX      40U /* "airtime.<name>.<field>" */

/* What a link gets. Ranges: onrp_airtime_field_range(). */
struct onrp_airtime_link {
	uint8_t repetition;   /* frames between its allocations; 0: none (random access only) */
	/* subslots of its UL and of its DL part, 2..8; in a
	 * profile 0: the network's (struct onrp_mac_fixed) */
	uint8_t length;
	uint8_t listen_every; /* the node listens in every n-th allocation (impl.) */
	bool always_listen;   /* its receiver is on between its operations: DL at once (impl.) */
};

/* The fields of a link, as `tunable` bits and in key names. */
enum onrp_airtime_field {
	ONRP_AIRTIME_REPETITION = 1U << 0,    /* "repetition" */
	ONRP_AIRTIME_LENGTH = 1U << 1,        /* "length": code only, never tunable (C2) */
	ONRP_AIRTIME_LISTEN_EVERY = 1U << 2,  /* "listen_every" */
	ONRP_AIRTIME_ALWAYS_LISTEN = 1U << 3, /* "always_listen", 0 / 1 */
};
#define ONRP_AIRTIME_FIELDS 4U
/* What may be tunable: not the length, which shapes the frame map and
 * the transport blocks (nothing that can break a running
 * network is configuration). */
#define ONRP_AIRTIME_ALL    0x0DU

struct onrp_airtime_profile {
	/* Its number in the configuration (MacConfig.airtime, rule C2): the
	 * app's, unique among the registered ones; 0 the stack's default. */
	uint8_t id;
	const char *name;              /* [a-z0-9_], at most ONRP_AIRTIME_NAME_MAX: for people */
	const char *label;             /* for the UI, at most ONRP_AIRTIME_LABEL_MAX */
	struct onrp_airtime_link link; /* its values unless the configuration sets one */
	uint8_t tunable;               /* enum onrp_airtime_field: set by configuration */
};

/* The node a profile is chosen for: its Association Request (6.4.2.4). */
struct onrp_airtime_who {
	uint32_t long_id;
	bool power_const; /* Power Const: it has power constraints */
	bool ft_mode;     /* FT Mode: it also operates as an FT (routes) */
	bool pledge;      /* joining: no MAC security yet */
	/* It may route (RD Capability: both modes, rule E1). A spare a node
	 * without a parent can ask only if it listens always. */
	bool can_route;
};

/* A profile's length: the network's part length (struct onrp_mac_fixed:
 * 4 subslots at MCS3 by default, 180 octets of payload up, 173 down).
 * */
#define ONRP_AIRTIME_LENGTH_NETWORK 0U

/* The stack's: repetition 100 (1 s), the network's length, every
 * allocation, all tunable. Always registered. */
extern const struct onrp_airtime_profile onrp_airtime_default;

/* Register a profile (once; again: 0). -EINVAL: a bad name or label, a
 * value out of range, a name taken or a key hash another profile has;
 * -ENOSPC: full. */
int onrp_airtime_profile_register(const struct onrp_airtime_profile *p);
/* Back to the default alone: an app that sets up its profiles anew (and
 * the tests, between scenarios). The selector stays. */
void onrp_airtime_profiles_reset(void);
const struct onrp_airtime_profile *onrp_airtime_profile_find(const char *name);
const struct onrp_airtime_profile *onrp_airtime_profile_by_id(uint8_t id);
const struct onrp_airtime_profile *onrp_airtime_profile_by_id(uint8_t id);
/* The i-th registered (0: default); NULL past the last. */
const struct onrp_airtime_profile *onrp_airtime_profile_at(unsigned int i);

/* The app's selection; NULL: default for every node. A profile it gives
 * that is not registered counts as NULL. */
typedef const struct onrp_airtime_profile *(*onrp_airtime_selector_t)(
	const struct onrp_airtime_who *who);
void onrp_airtime_selector_set(onrp_airtime_selector_t sel);
/* The stack's profiles for a network — battery (id 1), router (2),
 * listening (3) — registered, and selected by what a node's Association
 * Request says (cfg_airtime_std.c). onrp_node_init() calls it: every
 * parent, the sink and each router, gives the same links. Nothing when
 * the app set a selector of its own before. */
void onrp_airtime_standard(void);
const struct onrp_airtime_profile *onrp_airtime_select(const struct onrp_airtime_who *who);

/* A field: its key name ("repetition", …) and range; NULL / -EINVAL for
 * no single field. */
const char *onrp_airtime_field_name(unsigned int field);
int onrp_airtime_field_range(unsigned int field, int32_t *min, int32_t *max);
/* p's key of a field: "airtime.<name>.<field>"; the length or -EINVAL /
 * -ENOSPC. */
int onrp_airtime_key(const struct onrp_airtime_profile *p, unsigned int field, char *buf,
		     size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_AIRTIME_H_ */
