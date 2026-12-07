// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulator as a program (plan 9.1): a network of the stack's nodes
 * (<onrp/node.h>) in one simulated world (<onrp/sim.h>), driven by text
 * commands and answering with events. The same two functions serve the
 * web page (WebAssembly) and the command line (eng_cli.c).
 *
 * Commands, one per call (names: up to 11 letters or digits; metres):
 *
 *   reset [seed] [fading_db] [exp]  an empty world; exp: ten times the
 *                                   path-loss exponent (30 open ground, a
 *                                   link carries about 250 m; 45 indoors
 *                                   with walls, about 40 m)
 *   node <name> <x> <y> [sink|sleepy]
 *                                   a node; `sink` the gateway's radio,
 *                                   `sleepy` one that sleeps between its
 *                                   slots and routes for nobody
 *   start                           every node on (later ones start at once)
 *   run <ms>                        simulated time
 *   off <name> | on <name>          its power
 *   move <name> <x> <y>
 *   sleepy <name> on|off            it associates anew with the other link
 *   send <from> <to> <octets> [q1]  one message: a node to `backend`, or
 *                                   the sink to a node; q1: confirmed
 *   pace <s>                        the nodes' report period (default 10)
 *   radio on|off                    every transmission and reception as events
 *   log on|off                      the MAC's log lines as events
 *   state                           one line per node, one for the network
 *
 * Events: JSON objects, one per line, with "ev" and the world time "t" in
 * ms ("link", "parent", "role", "data", "msg", "sent", "air", "log",
 * "node", "net", "err"); doc/simulator/engine.org lists their fields.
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

#ifdef __cplusplus
}
#endif

#endif /* SIM_ENGINE_H_ */
