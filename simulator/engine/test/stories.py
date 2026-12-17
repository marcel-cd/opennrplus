# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
"""The examples do what their stories say: `make test`.

Reads each scenario's events from the command-line build and checks the
trees at its `state` lines.
"""

import json
import subprocess
import sys


def run(*files):
    """The events of the scenario files, and the program's exit code."""
    r = subprocess.run(["build/onrp-sim", *files], capture_output=True, text=True)
    return [json.loads(line) for line in r.stdout.splitlines()], r.returncode


def with_seed(scenario, seed):
    """The scenario with another seed for its world, as a file in build/."""
    out = f"build/seed-{seed}.sim"
    with open(scenario) as src, open(out, "w") as dst:
        for line in src:
            p = line.split()
            dst.write(" ".join(["world", str(seed)] + p[2:]) + "\n" if p[:1] == ["world"] else line)
    return out


def snapshots(scenario):
    events, _ = run(scenario)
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

    # A developer's own system, with the firmware's settings file.
    ev, code = run("../../firmware/conf/dev.conf", "scenarios/warehouse.sim")
    summ = [e for e in ev if e["ev"] == "summary"]
    res = [e for e in ev if e["ev"] == "result"]
    tags = [e for e in res[:len(res) // 2] if e["kind"] == "tag"]
    sensors = [e for e in res[:len(res) // 2] if e["kind"] == "sensor"]
    good &= check(f"warehouse: up after {summ[0]['up_s']} s, {summ[0]['delivered']} of "
                  f"{summ[0]['sent']} reports, its limits met",
                  code == 0 and summ[0]["linked"] == 26 and summ[0]["delivered"] == summ[0]["sent"]
                  and not any(e["ev"] == "err" for e in ev)
                  and all(e["ok"] for e in ev if e["ev"] == "expect"))
    good &= check("warehouse: nothing lost while a router is off",
                  summ[1]["linked"] == 25 and summ[1]["lost"] == 0)
    good &= check(f"warehouse: a tag that sleeps has its radio on {tags[0]['tx_ms'] + tags[0]['rx_ms']} ms "
                  f"of 30 min; about {tags[0]['ua_on']} uA with the radio left activated, "
                  f"{tags[0]['ua_off']} uA switched off between",
                  all(t["tx_ms"] + t["rx_ms"] < 5000 and t["ua_off"] < t["ua_on"] and t["days_off"] > 0
                      for t in tags))
    good &= check("warehouse: the backend's messages reach the tags", all(t["dl_got"] >= 5 for t in tags))
    good &= check("warehouse: sensors on slots need no random access", all(s["ra"] < 5 for s in sensors))

    # Links at the edge, with fading, with ten seeds: a router whose parent
    # answers two times in three keeps it, and every report arrives.
    sent = got = losses = bad = 0
    for seed in range(5, 15):
        ev, code = run("../../firmware/conf/dev.conf", with_seed("scenarios/fading.sim", seed))
        summ = [e for e in ev if e["ev"] == "summary"][0]
        sent += summ["sent"]
        got += summ["delivered"]
        losses += sum(e["link_losses"] for e in ev if e["ev"] == "result")
        bad += code != 0 or summ["dup"] != 0
    good &= check(f"fading, ten seeds: {got} of {sent} reports arrived, none twice, the limits "
                  f"hold in every run; a link was lost {losses} times in all",
                  bad == 0 and got == sent and losses <= 5)

    ev, code = run("test/broken.sim")
    said = " ".join(e["s"] for e in ev if e["ev"] == "finding")
    good &= check("a bad setup: the node out of reach is named; its limits fail",
                  code != 0 and "without a way to the gateway (far)" in said
                  and [e["ok"] for e in ev if e["ev"] == "expect"] == [False, False])

    ev, code = run("test/typo.conf", "scenarios/line5.sim")
    good &= check("a settings file with a mistyped setting: said, and the run fails",
                  code != 0 and any(e["ev"] == "err" and "does not have" in e["s"] for e in ev))
    sys.exit(0 if good else 1)


main()
