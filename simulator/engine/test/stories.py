# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
"""The examples do what their stories say (plan 9.1): `make test`.

Reads each scenario's events from the command-line build and checks the
trees at its `state` lines.
"""

import json
import subprocess
import sys


def snapshots(scenario):
    out = subprocess.run(["build/onrp-sim", scenario], capture_output=True, text=True, check=True).stdout
    events = [json.loads(line) for line in out.splitlines()]
    snaps, cur = [], {}
    for e in events:
        if e["ev"] == "node":
            cur[e["name"]] = e
        elif e["ev"] == "net":
            snaps.append((e, cur))
            cur = {}
    return events, snaps


def hops(nodes, name):
    h = 0
    while nodes[name]["parent"] and h < 16:
        name = nodes[name]["parent"]
        h += 1
    return h if nodes[name]["sink"] else -1


def check(what, ok):
    print(("ok    " if ok else "FAIL  ") + what)
    return ok


def main():
    good = True
    _, s = snapshots("scenarios/line5.sim")
    net, n = s[-1]
    good &= check("line of 5: all five linked, the last one five hops away",
                  net["linked"] == 5 and hops(n, "n5") == 5 and net["lost"] == 0)

    _, s = snapshots("scenarios/hall30.sim")
    net, n = s[-1]
    deepest = max(hops(n, k) for k in n)
    good &= check(f"hall of 30: all linked ({net['linked']}), {net['routers']} routers, "
                  f"deepest {deepest} hops, {net['delivered']} reports, none lost",
                  net["linked"] == 30 and deepest >= 2 and net["lost"] == 0 and net["delivered"] > 500)
    good &= check("hall of 30: no node that sleeps routes",
                  not any(v["sleepy"] and v["router"] for v in n.values()))

    ev, s = snapshots("scenarios/router-dies.sim")
    formed, added, healed, back = s
    good &= check("a router dies: the line forms, n3 behind n2",
                  formed[0]["linked"] == 4 and formed[1]["n3"]["parent"] == "n2")
    good &= check("a router dies: the added node joins", added[0]["linked"] == 5)
    good &= check("a router dies: n3 and n4 are back through the other router, nothing lost",
                  healed[1]["n3"]["parent"] == "alt" and hops(healed[1], "n4") == 4
                  and healed[0]["lost"] == 0)
    down = [e for e in ev if e["ev"] == "link" and e["node"] == "n3" and not e["up"]]
    up = [e for e in ev if e["ev"] == "link" and e["node"] == "n3" and e["up"] and down
          and e["t"] > down[0]["t"]]
    good &= check(f"a router dies: n3 without a way for {up[0]['after'] / 1000:.0f} s" if up else
                  "a router dies: n3 comes back", bool(up) and up[0]["after"] < 60000)
    good &= check("a router dies: the router is back in the network", back[0]["linked"] == 5)
    sys.exit(0 if good else 1)


main()
