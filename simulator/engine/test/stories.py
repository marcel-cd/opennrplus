# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
"""The examples do what their stories say: `make test`.

Reads each scenario's events from the command-line build and checks the
trees at its `state` lines. The build is the one ONRP_SIM names: `make
test` gives the checked program (build/onrp-sim-san, ../san.mk).
"""

import json
import os
import re
import subprocess
import sys

SIM = os.environ.get("ONRP_SIM", "build/onrp-sim")
RUN_S = 300  # a run of these takes 3 s at most in the checked program


def run(*files):
    """The events of the scenario files, and the program's exit code.

    The program writes nothing to standard error and ends within seconds
    with 0, or with 1 when a command or a limit failed: anything else is a
    sanitizer's report, a crash or a run that does not end, and no story
    holds.
    """
    try:
        r = subprocess.run([SIM, *files], capture_output=True, text=True, timeout=RUN_S)
    except subprocess.TimeoutExpired:
        sys.exit(f"FAIL  {SIM} {' '.join(files)}: no end after {RUN_S} s")
    if r.stderr or r.returncode not in (0, 1):
        print(r.stderr, end="")
        sys.exit(f"FAIL  {SIM} {' '.join(files)}: a fault, exit code {r.returncode}")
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

    ev, code = run("test/full.sim")
    said = " ".join(e["s"] for e in ev if e["ev"] == "finding")
    good &= check("reports faster than their link takes them: the nodes are named, and how many "
                  "reports one could not hand over",
                  re.search(r"could not hand over reports \(a, b\), up to \d{1,4}:", said) is not None)

    ev, code = run("test/typo.conf", "scenarios/line5.sim")
    good &= check("a settings file with a mistyped setting: said, and the run fails",
                  code != 0 and any(e["ev"] == "err" and "does not have" in e["s"] for e in ev))

    ev, code = run("test/odd.sim")
    at = {e["name"]: (e["x"], e["y"]) for e in ev if e["ev"] == "node"}
    res = {e["name"]: e for e in ev if e["ev"] == "result"}
    good &= check("numbers no world has: a node too far away stands 1000 km out, an "
                  "interferer too loud is taken, a node that draws nothing gets no days",
                  code == 0 and not any(e["ev"] == "err" for e in ev)
                  and at["far"] == (10**9, -10**9) and at["edge"] == (10**9, 5)
                  and res["far"]["ua_on"] == 0 and res["far"]["days_on"] == 0
                  and res["far"]["days_off"] == 0)

    ev, code = run("test/refused.sim")
    summ = [e for e in ev if e["ev"] == "summary"][0]
    data = [e for e in ev if e["ev"] == "data"]
    good &= check("a kind with a message larger than any: refused, and its nodes report "
                  f"with the size they had ({len(data)} reports of 24 bytes)",
                  code == 1 and sum(e["ev"] == "err" for e in ev) == 4
                  and [e["name"] for e in ev if e["ev"] == "result"] == ["gw", "a"]
                  and len(data) > 10 and all(e["len"] == 24 for e in data)
                  and summ["delivered"] == summ["sent"] == len(data))

    # Slots in every frame: the search for a frame without one ends, and
    # the scan that wanted the frame is not made.
    ev, code = run("test/no-frame.sim")
    at = {e["name"]: e for e in ev if e["ev"] == "node"}
    said = [e for e in ev if e["ev"] == "log"]
    no_cell = [e for e in said if e["node"] == "n7" and "no whole frame" in e["s"]]
    left_out = [e for e in said if e["node"] == "gw" and "left out" in e["s"]]
    good &= check(f"slots that leave a scan no frame: the run ends; the node asked to route says "
                  f"{len(no_cell)} times that it has no cell and reports on ({at['n7']['got']} "
                  "arrived); the gateway leaves its re-scan out once",
                  code == 0 and len(no_cell) >= 10 and at["n7"]["linked"]
                  and at["n7"]["children"] == 0 and at["n7"]["got"] >= 25
                  and at["n7"]["lost"] == 0 and len(left_out) == 1)

    ev, code = run("test/unfit.sim")
    errs = [e["s"] for e in ev if e["ev"] == "err"]
    net = [e for e in ev if e["ev"] == "net"][-1]
    good &= check("settings the stack does not take: each `node` is refused with the stack's "
                  "reason and changes nothing; with the settings right the network forms",
                  code == 1 and len(errs) == 4
                  and all("the stack does not take the settings" in s for s in errs)
                  and "beacon.cluster_period_ms" in errs[0] and "rach.every_frames" in errs[1]
                  and "multiple of 5" in errs[2] and "assoc.reject_time_s" in errs[3]
                  and net["nodes"] == 3 and net["linked"] == 2 and net["routers"] == 2)
    sys.exit(0 if good else 1)


main()
