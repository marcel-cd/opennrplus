// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulator as a program: a network of the stack's nodes
 * (<onrp/node.h>) in one simulated world (<onrp/sim.h>), driven by text
 * commands and answering with events. The same two functions serve the
 * web page (WebAssembly) and the command line (eng_cli.c).
 *
 * Commands, one per call (names: up to 11 letters or digits; places in
 * metres, up to 1000 km from the origin, farther counts as 1000 km):
 *
 *   reset [seed] [fading_db] [exp]  an empty world; exp: ten times the
 *                                   path-loss exponent (30 open ground, a
 *                                   link carries about 250 m; 45 indoors
 *                                   with walls, about 40 m)
 *   node <name> <x> <y> [sink|sleepy|app]
 *                                   a node; `sink` the gateway's radio,
 *                                   `sleepy` one that sleeps between its
 *                                   slots and routes for nobody, `app` one
 *                                   that runs the developer's app (the
 *                                   command line: eng_app())
 *   start                           every node on (later ones start at once)
 *   run <ms>                        simulated time
 *   off <name> | on <name>          its power
 *   move <name> <x> <y>
 *   sleepy <name> on|off            it associates anew with the other link
 *   send <from> <to> <bytes>|0x<hex> [q1]
 *                                   one message: a node to `backend`, or
 *                                   the sink to a node; its length, or its
 *                                   bytes in hex; q1: confirmed
 *   gpio <name> <pin> 0|1           an input of an app's node (a button)
 *   pace <s>                        the nodes' report period (default 10)
 *   radio on|off                    every transmission and reception as events
 *   log on|off                      the MAC's log lines as events
 *   state                           one line per node, one for the network
 *
 * Events: JSON objects, one per line, with "ev" and the world time "t" in
 * ms ("link", "parent", "role", "data", "msg", "sent", "air", "log",
 * "app", "gpio", "node", "net", "err"); doc/simulator/engine.org lists
 * their fields.
 */

#ifndef SIM_ENGINE_H_
#define SIM_ENGINE_H_

#ifdef __cplusplus
extern "C" {
#endif

/* Run one command. 0, or a negative errno (an "err" event says why). */
int eng_exec(const char *line);

/* The events since the last call, NUL-terminated; valid until the next
 * eng_exec(). Events that did not fit its buffer are counted in the
 * network's line ("dropped"). */
const char *eng_out(void);

/* The developer's app (the command line only): its library, built for
 * the PC (simulator/app/), for the nodes added with `app` from now on —
 * a copy each. 0, or a negative errno (an "err" event says why). */
int eng_app(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* SIM_ENGINE_H_ */
