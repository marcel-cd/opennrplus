# The mesh: how it forms and how it heals

Plan 01, 4.5. **The design, decided point by point with the user on
2026-12-03 (section 17); nothing of it is built.** Asked for
by the user 2026-12-03: multi-hop "is not only about PT / FT, it is also
about forming the mesh and healing it", and how fast and how large "should
be configurable, different use cases have different requirements".
Proposed by Claude and corrected by the user where section 17 says
so; the binding form of the rules is in `doc/architecture.md`
("Implementation choices": E1, L1, H1, F1, Q1, A1).

Order of work (decided by the user 2026-12-03): this document, then the
simulator, then boards.

## What the standard gives, and what it leaves to us

TS 103 636-1 5.3 describes the idea: a tree of clusters under the
device with the internet connection (the sink), "no central
coordinator", "all radio devices can route data; whether an RD is
routing data is based on an autonomous decision of the RD".

| Given by the standard | Clause |
|---|---|
| A node takes the FT with the lowest route cost, then the strongest signal, if the signal is good enough (RSSI-2 ≥ sensitivity + MinQuality) | -4 5.1.4 |
| Route cost 0–255 in the beacon's Route Info IE, at least +1 per hop; the formula is ours | -4 6.4.3.2 |
| Moving to a better FT: it must be better by RelQuality, CountToTrigger beacons in a row | -4 5.7 |
| An FT can tell its members about other FTs (ID, channel, time of their beacon) | -4 6.4.3.6 Neighbouring IE |
| An FT can say "memory full, hold your data" and "associate again" | -4 6.4.3.13 RD Status IE |
| An FT can end an association with a cause: mobility, not operating in FT mode, no resources, … | -4 6.4.2.6 |
| A packet carries a hop count and a hop limit | -5 5.3.4 |
| Downlink: flooding down the tree, or a path written by the sink | -5 5.2.8.3, 5.2.9 (D1) |

Left to us — this document:

| Open | Section |
|---|---|
| Who becomes a router, and when | 1 |
| The order in which a network comes up, and how long it takes | 2 |
| Loops, and stale route costs | 4 |
| What a router does with its children while it has no parent | 5 |
| How a node finds its next parent quickly | 6 |
| When a node leaves a working parent for a better one | 7 |
| A gateway or a router that restarts or is gone | 8 |
| Joining, keys and settings across several hops | 9, 10 |
| Many cells next to each other | 12 |

## What Contiki-NG's RPL-lite does

Our architecture reimplements RPL-lite as an algorithm, so its answers
were read in the source (`os/net/routing/rpl-lite/`, `os/net/
link-stats.c`, the TSCH defaults) on 2026-12-03, after the user asked.
No code is taken over. The first draft of this document had not looked;
what changed because of it is marked "from RPL-lite" below.

| Question | RPL-lite | Here |
|---|---|---|
| Who routes | every node, unless set "leaf only"; a node becomes a parent because a child chose it | not every node: a parent appoints a few of its children, by its own choice or when one was asked (1) |
| How good is a link | **measured**: transmissions per delivered packet (ETX), averaged; a link not used yet is assumed to need 2–3 | the same, from the HARQ counts we have (3) — the draft used the beacon's signal only |
| Cost of a path | the parent's rank + the link's ETX | the same (3) |
| Not a parent | a link needing more than 4 transmissions; a path above a limit | the same (3) — the draft could not leave a parent with a bad but living link |
| When to change parent | only if the other path is better by more than 1.5 transmissions, or has been better at all for 10 minutes | the same (7) — the draft moved for any gain |
| Trusting a neighbour | only "fresh" figures count (4 transmissions within 10 minutes); it probes neighbours every 90 s | a node scans in the background if its setting says so; a candidate counts after CountToTrigger of its beacons (7) |
| No parent | says "infinite rank" at once, asks around every 30 s, stays for 5 minutes, then leaves | says "no route" at once, keeps its cell for the hold (5) — the draft said nothing for 60 s |
| Loops, prevention | a node's rank may grow by at most 8 hops' worth above its lowest; saying "infinite" first frees it | stricter: no growth without "no route" first (4), since an association shows who is whose child |
| Loops, detection | every packet carries its sender's rank and direction; a mismatch refreshes the sender's information | the association shows the direction: an uplink from the own parent is the mismatch (4) |
| When a node takes children | only after the root acknowledged its registration (DAO-ACK): the way up and down is proven | a router opens its cell when its parent appointed it (1, 2): the next parent decides, not the gateway — new from RPL-lite |
| Downlink routes | the node registers with the root after a parent change (4 s later), repeated until acknowledged, valid 30 minutes | Route Register (D1) |
| Nothing in range | scans without a pause | pauses that grow (6) — ours |

## Words

- **Sink:** the gateway's radio, an FT with route cost 0.
- **Router:** a node that is a PT towards its parent and an FT towards
  its own children (TS 103 636-1: RD FT,PT). Its children and it are a
  **cell** (the standard: cluster).
- **Leaf:** a node that is only a PT.
- **Orphan:** a node whose parent is gone and that has no new one yet.
- **A node that listens / a node that sleeps:** one follows its
  parent's cluster beacons, the other wakes only for its own slots and
  keeps time through the ACK (T2) — so nothing it needs may arrive only
  in a beacon. Which it is, is its airtime policy, chosen by the
  network's application. **The stack knows no power source** (the user
  2026-12-03: "there is no such thing as battery in the stack"); what
  an application knows about its device it gives the stack as a cost
  and as settings.
- **Own cost:** a number the application gives its node's stack
  (`mesh.own_cost`, default 0), added to the cost the node would
  advertise as a router. A node whose cost is high does not become a
  router (section 1).

## 1 Who routes

Proposed 2026-12-03, from the user's corrections: **not every node
routes**; the routers are to be spread evenly; no election by measuring
how many routers are nearby; the children per parent are a setting
(the user: "a config value to set max child nodes per parent" — it
exists, `assoc.max_children`). The limit on routers per parent is
Claude's addition. Written up with the user's yes of 2026-12-03; the
rule itself is decided with section 17.

**One rule: only a parent makes one of its children a router.** It
does so in two cases.

1. **By its own choice.** A node that can route says so when it
   associates: its RD Capability IE names both modes (-4 6.4.3.5). It
   says so only while **its cost is not too high** — its parent's cost
   + its link's + its own cost, at most `mesh.router_max_cost` (the
   user 2026-12-03: "a node with high cost should not become a router
   node"). As such children associate, the parent gives the
   router role to those **at the edge of its cell** — the ones it hears
   weakest but still well — up to `mesh.routers_per_parent`. The others
   stay ordinary members: the spares.
2. **Because a node without a parent asked.** After a search pass
   that found no parent, it asks in every later pass, on each channel
   right before it listens there: "route for me", in a broadcast frame
   that names nobody (any device may broadcast once it has chosen a
   channel, -4 5.2.2). It cannot name a member: a member's uplinks are
   HARQ packets (format 000), which a searching receiver does not get
   on the nRF9151 — the user chose the ask without a name ("1a",
   2026-12-03). Every member that listens always, may route and does
   not route passes it on in its next uplink, with the RSSI it heard it
   at, and its parent decides:

| At the parent | It |
|---|---|
| fewer routers than the limit | appoints, of the children that passed it on and are eligible (as in case 1), the one that heard it best — before the edge rule, and also after a router gave the role back |
| it already made a router for that node | nothing: one router per asking node, until that one gives the role back (it had no child for `mesh.router_idle_s`) |
| the limit reached | waits: a router without children gives the role back within `mesh.router_idle_s`, then the next ask is served |
| the ask came plain (a new node) | only while joining is open (section 9) |

   Nobody answers the asking node: it finds the new cell in its search
   — or not, and asks on. A node nobody can route for stays without a
   parent and is listed under Problems (the cloud has not heard from
   it); the pauses between its search passes are those of section 6.

How it is said on air: the standard has no message for "you route now"
or "route for me", so both are OpenNR+ IEs (-4 6.3.4, as the time
correction): the appointment and its end in a unicast from the parent;
the request in an RD Broadcast (-4 6.3.3.4) from the asking node,
passed on in the member's uplink. It is sealed with the network keys
(the broadcast address as the receiver in the IV, -4 5.9.1.3); a new
node's, which has none, goes plain and counts only while joining is
open. Only members that listen always hear it: which those are is
their airtime policy, so the network's application gives a node that
may route (it is told, `onrp_airtime_who.can_route`) a link that
listens always — in the simulator's application, the policy "spare".

**The two limits** shape the tree, and with it how evenly the load is
spread:

| Setting | Default | What it does |
|---|---|---|
| `assoc.max_children` (exists) | 32 | children per parent; a full parent refuses with the standard's cause, and the node goes to another router or asks a member |
| `mesh.routers_per_parent` (new) | 3 | routers among them; 0: a network without routers. Never above `assoc.max_children`: the two are checked together — the build stops, and the cloud refuses a change that breaks it |

With 3 routers per parent and three levels of routers below the
gateway there are 40 cells: room for about 320 nodes at 8 children per
parent, about 1280 at 32.

**Nodes come and go:**

| Event | What happens |
|---|---|
| A new node in range of a router | joins it |
| A new node out of range | asks; a member that heard it is made a router |
| A router is unplugged | its parent misses it within `keepalive.forget_after` (30 s) and appoints a spare; children that do not hear the new one ask |
| A router's children all leave | it gives the role back after `mesh.router_idle_s` |
| A spare leaves | nothing |
| No member that listens and may route near a lost node | nobody can route for it: Problems |

An application that does not want its node to route gives it a high
own cost (255: never). There is no separate "role" setting.

Where the two parts come from: a parent that takes at most a set
number of router children is ZigBee's rule of 2004; a node without a
router asking a connected neighbour to become one was published in
2003 and is free today. Neither decides from the density of routers,
from a count of routers in the network, or by overhearing a join that
nobody answered — the methods others hold rights on.

What the simulator has to show (section 15): how evenly "the edge
first" spreads routers when a parent knows only signal strength; and
whether tight limits leave nodes without a parent that a spare could
have served.

**Built in 4.5b (simulator, 2026-12-03)**:

- The parent asks once a Cluster Beacon period, one child at a time:
  of the children that may route, associated a period at least, heard
  well (their UL TBs need 2 transmissions or fewer, measured by the
  parent), the weakest. The ask is the OpenNR+ route IE in its answers
  until the child re-associates with FT Mode (setup cause "change
  operating mode", by random access before its cell starts — rule T3);
  that keeps the child's link, HARQ and queue, only its slot changes.
  Not taken up within `keepalive.forget_after` UL periods (30 s) it
  lapses: the child sends at least once each, so it had that many
  answers.
- **Idle routers give the role back** (the user 2026-12-03, choice
  "b"): in a first run most appointed routers had nobody to serve —
  30 nodes in a hall with 2, 3 and 4 routers per parent gave 8, 9 and
  19 routers, of them 5, 7 and 14 without a child; in one room every
  router was idle. A router without a child for `mesh.router_idle_s`
  (300 s) re-associates as PT only; its parent then asks no more on its
  own — the next at the edge would be idle too — and routers come on
  need only ("route for me"). With that: the hall ends with 2 routers,
  both serving, every node with a parent, 3 levels (12, 12, 5 nodes);
  the room with none.
- **"Route for me"** (case 2): a room, the gateway and four nodes that
  may route, the routers the gateway made given back; then a node
  starts that cannot hear the gateway. Its first pass (11 channels,
  2 s each) finds nothing; it asks in the second; 1.8 s after its first
  ask the gateway makes the member that heard it best (−76 dBm) a
  router; the appointment reaches that member with its next answer
  (6.7 s: the keep-alive comes every 10 s); its cell begins 1.3 s
  later; the node finds it in the same pass and joins — 44.5 s after
  its start, 11 asks, its reports over 2 hops. Without a member that
  may route: it asks on (49 in 2 min), nothing else changes. A new
  node (a pledge): its asks are passed on, but no router is made until
  joining opens — then one, not one per ask (its join through that
  router is 4.5d). Hall and room above: unchanged in their numbers
  with every spare listening always (2–3 routers in the hall).

What was looked at before (2026-12-03): the standard leaves the choice
to the device (-1 5.3.1); ETSI's evaluation simulated 0.1 % and 0.5 %
of the devices as routers (TR 103 810, A.4.3); a 2026 study of DECT NR+
topology construction elects routers dynamically and brought their
share from 34 % to 15 % of 700 nodes, with 5–8 % of nodes left
unconnected in its indoor model (arXiv 2610.12671); the smart-city
profile asks an FT to place its beacon evenly between those it hears
(TS 103 874-2 7.2.1.5.3). The first drafts of this section had "every
mains node offers itself", as RPL-lite does; the user rejected that.

## 2 How a network comes up

1. **The gateway** scans, takes a channel, sends beacons with route
   cost 0 (built).
2. **Nodes in its range** search (11 channels, 2 s each: 22 s a pass),
   take the best FT (section 3) and associate (built).
3. **A node its parent made a router** (section 1) then plans its own cell: a channel (section 12) and
   where its frame starts, so that its parent's slot falls into a block
   it keeps free (`doc/stack/mac.md`, Mesh). It tells its parent in the
   Association Request that it is an FT, with its beacon timing (T1).
   The gateway gives it the `router` airtime policy (a slot every
   100 ms). Then it beacons with cost = its parent's + its link's.
   It keeps listening to its parent's cluster beacons: that is how a
   new cost, "no route" (section 4) and "joining is open" (section 9)
   reach it within one beacon period.
   **It opens its cell on its parent's word** — the appointment of
   section 1 — and on nothing further up: the user 2026-12-03, "not
   based on gateway, based on the next parent (which could be the
   gateway of course)". A node deals with its next parent only; so a
   branch forms and heals the same way however far the gateway is.
4. **Nodes out of the gateway's range** hear only that router and
   associate with it. And so on, level by level.

How long: a level can only start once the level above beacons. Per
level about 30 s (one search pass, the association, its parent's
appointment, the router's own scan, its first beacon), 45 s when a pass
just missed it. Four hops:
2–3 minutes after everything was switched on together.

Everyone starting together (after a power cut) asks in the same random
access windows: 8 subslots every 100 ms, two requests fit. Two brakes:
a random wait before the first request (`mesh.start_jitter_s`,
default 0–5 s), and the standard's backoff (contention window 8 to
256 subslots) with the FT's reject time when its table is full.

## 3 Route cost and choosing a parent

Rule A1 stands: no Load Info; cost and link quality decide. From
RPL-lite (its MRHOF): the link's quality is **measured**, not guessed
from the signal alone.

- **A link's cost** is the number of transmissions a radio block needs
  to get through, averaged over the recent ones — the HARQ counts the
  MAC keeps (sent, acknowledged, sent again, given up). 8 units per
  transmission: a perfect link costs 8, one that needs every block
  twice 16. A link not used yet is assumed to need 2 transmissions, 3
  when its beacon is weak (near MinQuality): unknown is never better
  than known.
- **A node's cost** is its parent's + its link's. The standard's "at
  least + 1 per hop" holds; 254 is 31 perfect hops.
- **Not a parent:** a link that needs more than 4 transmissions per
  block (cost 32) — so a node leaves a parent it still hears but hardly
  reaches; "no route" (255, section 4);
  for a router, what the loop rule forbids.
- **Choice** (-4 5.1.4, "calculate its own route cost to detected
  RDs"): among FTs with a good enough signal, the one through which the
  node's own cost is lowest, then the strongest signal. Built today:
  the lowest advertised cost, then the signal — the link's part is new.
- `mesh.cost` = `hops` counts every link as 8, for networks that want
  the fewest hops whatever the links are like.

## 4 No loops

How a loop would form: router R loses the gateway. Its child, router
C, still beacons its old cost. R searches, hears C, takes it as parent.
Now R sends up through C and C through R; both raise their cost for
ever.

1. **Parent and child are never the same device.** An FT refuses an
   association from its own parent, and a router does not ask its own
   child. Local, at once; RPL has no association to tell it this.
2. **"No route" at once** (from RPL-lite's infinite rank). A router
   without a parent beacons **cost 255** from its next beacon on. The
   routers below it listen to its beacons, so within one beacon period
   per level the whole branch knows. 255 as "no route" is our choice:
   the standard allows 0–255 and says a tree never needs more than 254.
3. **Never up into its own branch.** Everything below a router has a
   higher cost than the router. So a router may take at once an FT
   whose cost is **not higher than its own last cost**: that FT cannot
   be below it. Any other FT it may take only after it has shown "no
   route" for one cluster beacon period per possible level
   (`mesh.router_max_cost` / 8: 8 × 2 s = 16 s):
   by then every router that was below it shows 255 itself or has found
   another way up. A full search pass takes 22 s, so in practice the
   wait is over when the pass is.
4. **Caught if it happens anyway.** A packet's hop limit ends a circle.
   A router that receives an uplink packet from its own parent, or one
   it once sent itself, has found a loop: it leaves its parent and goes
   to "no route". Counted in the diagnostics; it should stay 0.

**Built in 4.5c (simulator, 2026-12-04):** all four. An FT also refuses
a new child while it says "no route" (one that chose it from an older
beacon); "from its own parent" needs no check, rule 1 makes it
impossible. Rule 3's wait: `mesh.router_max_cost` / 8 Cluster Beacon
periods from the moment its beacons said "no route", against the cost
they said before.

RPL-lite is looser at 3 (a node may sink up to 8 hops' worth at once)
and repairs the loops that follow. We can afford the stricter rule: the
wait hides behind the search.

Leaves cannot close a loop: nothing is below them.

## 5 Losing the parent

**Noticing** (built, the settings exist):

| Who | How | With the defaults |
|---|---|---|
| A router (it follows its parent's beacons, rule L1) | `loss.max_missed` (3) cluster beacons missed | 6 s |
| A leaf | 3 uplinks without an answer: the next keep-alive and two more tries | ≤ 15 s |
| Anyone | the link needs more than 4 transmissions per block (section 3) | as the average moves: some ten blocks |

**A leaf** then looks for its next parent (section 6).

**A router** has children. As RPL-lite does, it **says so at once and
stays**: its beacons show "no route", its cell keeps running, and it
looks for a new parent.

- **Routers below it** hear that within a beacon period. One that has
  another acceptable parent moves to it (section 7's rules do not
  apply: any route beats none). One that has none stays associated,
  keeps its own cell and shows "no route" too. Nobody lets go of
  anybody yet; when a real cost comes back down the beacons, everything
  simply goes on.
- **Leaves** are not told during `mesh.orphan_hold_s` (default 60 s;
  RPL-lite waits 5 minutes before it gives up). The router goes on
  answering them and keeps their time; it keeps their uplinks in its
  buffers and answers "memory full" (RD Status IE) when those are full,
  so they keep their data and try again while their own
  `dlc.tx_discard_ms` allows. A leaf so never searches because of a gap
  its router rides out.
- **Found a parent in time:** the router sends what it held; its
  beacons show the new cost.
- **Not found in time:** it ends each child's association by unicast,
  cause "not operating in FT mode", stops its beacons and goes on as a
  plain node that searches. A leaf that sleeps gets this in its next
  slot; then it searches itself.

**Built in 4.5c (simulator, 2026-12-04):** "no route" from the next
beacon; the hold and the letting go (cause 12, "not operating in FT
mode", in each child's next listen occurrence; then the node stops the
FT); the forwarded uplinks kept in the router's 8 buffers until their
lifetime ends, "memory full" (RD Status IE, -4 6.4.3.13) in every answer
while all are taken, until half are free — a child holds its SDUs while
its FT's last answer said so. The router's search runs in the time its
cell leaves, at the subslot level (rule T3 a); with a new parent its
cell keeps its frames, the parent's grid at an offset (T3 b), and
children in the way move (T3 c). Numbers: section 8.

The hold is the main lever between two wishes: a short one sends the
leaves quickly to another router that may be in their range; a long one
rides out a gateway restart without a leaf below the first level
noticing. 0 tells the leaves at once.

## 6 The next parent, quickly

A full search is 22 s per pass with the receiver on. Proposed: every
node **remembers up to two other FTs** it heard (`backup`: ID, channel,
cost, signal, when its beacon comes): from its last search — today the
others are thrown away — and from later scans (section 7).

- Parent lost: it listens for the first backup's beacon on that one
  channel (≤ one cluster beacon period, 2 s; shorter while the remembered
  time is still good), associates in its next window. A router applies
  the loop rule first.
- No backup answers: a full search.
- **Nothing found at all:** today a node searches on without a pause —
  at about 47 mA with the receiver on. Proposed: after a pass without
  result it waits, doubling each time, up to `mesh.search_pause_max_s`
  (default 600 s); a button press searches at once.

With the defaults, from the last good moment to data flowing again:

| Who | With a backup | With a full search |
|---|---|---|
| A node that listens, a router | about 9 s (6 + ≤ 2 + association) | about 30 s |
| A node that sleeps | about 17 s | about 40 s |
| A router's leaves | 0 s, if the router finds a parent within the hold | their own row above, after the hold |

**Built in 4.5c (simulator, 2026-12-04):** two backups, the next two
FTs it would have chosen in its last search, their channels first in
the first pass after a loss and taken there at once; the pauses — the
second pass at once (it asks for a router in it), then one pass,
doubling, up to `mesh.search_pause_max_s`, each drawn between half and
the whole (rule N1, as RPL-lite's timers); every pass from a random
channel, and "route for me" at a random moment of the first 200 ms of a
channel's window — nodes that lost their parent together do not search
and ask in step (in the hall all far nodes' asks had collided). The
lost parent's channel comes right after the backups', in every pass,
and an FT heard there is taken at once like a backup: a parent that
restarts is back there (the user 2026-12-04, "ok"; a 10 s gateway
restart: its router back after 25 s instead of 46).

Later, not in the first version: the parent passing on what it knows
about other FTs (Neighbouring IE), so a sleeping node's backups stay
fresh without scanning.

## 7 A better parent

- **A node looks around in the background if its setting says so**:
  one channel at a time, all 11 within `mesh.scan_interval_s` (0:
  never). The setting is per node, given by its application — one that
  must save energy says never or rarely; routers default to 300 s. A router misses its own random access window for
  those 2 s; whoever asked then tries again. A candidate counts once
  CountToTrigger (4) of its beacons were heard (-4 5.7).
- **When to move** (from RPL-lite): only if the node's cost through the
  other FT is lower by more than `mesh.move_gain` (default 12: one and
  a half transmissions), or has been lower at all for
  `mesh.move_after_s` (default 600 s). The other link is not measured
  yet and counts as 2–3 transmissions (section 3), so a node leaves a
  working parent only for a clearly shorter path — and two equal
  parents do not make it swing.
- The move: end the old association (cause "mobility"), associate with
  the new one at once. A router keeps its cell and its children; only
  its cost changes.
- A node that never looks around stays with a parent that works, and
  still has the backups of its last search (section 6).

**Built in 4.5c-2 (simulator, 2026-12-04):** routers only look around —
for a battery leaf the receiver time costs more than a better parent
saves (2 s at 47 mA a look: 3.5 mA on average every 27 s, 26 µA once an
hour; the user 2026-12-04: "3.5mA is huge for a battery device", then
"yes"). A look: one channel, a Cluster Beacon
period + 2 frames, in the time its cell leaves; its FTs refresh the
backups. The count of 5.7 is kept, its rule is the cost (a stronger
parent one level deeper is worse). During its own move a router keeps
its last cost. Numbers: section 8.

## 8 What happens when …

| Event | What the network does | Who notices | With the defaults |
|---|---|---|---|
| A leaf's parent dies | the leaf takes its backup, else searches | that leaf | 9–40 s (section 6) |
| A router dies | its children take their backups or search; routers among them show "no route" and hold their leaves | its direct children, the routers below | 9–40 s; leaves further down notice nothing |
| A router loses its parent, another is in range | it shows "no route", re-attaches, shows its new cost | the routers below it (they stay, or move if they can); no leaf | 9–30 s without data for its branch, nothing lost that fits the buffers |
| A router loses its parent, none in range | "no route" down its branch at once; after the hold each router lets its leaves go and searches with pauses | its whole branch | 60 s, then each node's own search |
| The gateway restarts | first-level nodes re-associate (random wait, backoff); routers show "no route" and hold their leaves | the first level, the routers | 9–30 s; the gateway's route table refills from the Route Registers (D1), downlinks flood meanwhile |
| A link turns bad but its beacons are still heard | the node's measured link cost rises; above 4 transmissions per block the parent no longer counts | that node | some ten blocks, then section 6 |
| The gateway comes back on another channel | the backups point to the old channel: a full search | the first level | about 30–45 s |
| The gateway is gone | branch by branch the routers let go; everything searches with growing pauses | all | from 600 s on: one 22 s pass every 10 minutes per node |
| A second gateway is in range | nodes for which it is cheaper move to its tree (section 7); needs the cloud (J3) | those nodes | at their next look around |
| A dead router comes back | it joins as a node, plans its cell again, beacons; nodes for which it is better move back | nobody at once | — |

**Measured (simulator, 4.5c-1, 2026-12-04;** `test_mesh_heal.c`,
`test_mesh_restart.c`; every run without an overlap on any radio, no
loop):

- *A router loses its parent, another in range:* back under the other
  after 24 s; its leaf noticed nothing (no link lost) and lost no
  report — the router held them and sent them on.
- *None in range:* the leaf let go after 65 s (the hold, then its next
  listen occurrence); the router's cell stopped.
- *The gateway restarts after 10 s:* its router back after 25 s (its
  first pass tried the gateway's channel before the gateway was back,
  the second one first), its leaf held throughout — "memory full" after
  35 s, the leaf kept its reports, nothing lost; a leaf of the gateway
  back after 27 s.
- *After 60 s:* the router let its leaf go at the hold's end (60 s), was
  back after 62 s, made a router again; its leaf joined it again.
- *After 10 s on another channel:* the router back after 24 s, its leaf
  held, nothing lost; the gateway's leaf after 26 s.

**Measured (simulator, 4.5c-2, 2026-12-04;** `test_mesh_better.c`,
`test_mesh_restart.c`):

- *"No route" down two routers, no traffic:* the second router a beacon
  period behind the first — 1.4 s when the gateway went, 1.3 s when it
  came back; the leaf below held.
- *A better parent appears* (a router's way to the gateway opens; its
  cost there 16 against 18): it moves after 950 s (move_after_s, 600 s,
  plus the looks), once — none back in 20 min; its leaf noticed nothing,
  no report lost.
- *Two equal parents, fading ±6 dB:* 58 looks in 30 min, no move.
- *Its own uplink back* (rule L1, 4; a loop cannot come from looking
  around — a node below a router shows its cost plus at least 8 a hop,
  and the link to it counts 16 unmeasured — so the uplink is handed in):
  the router leaves its parent and is back after 2 s, its leaf held.

What can still get lost: what sat in a router that died, and what
waited longer than `dlc.tx_discard_ms` (a router that moves or loses its
parent keeps its queued SDUs for the next one, 4.5c-2). An acknowledgement from end to
end (CVG ARQ, -5 6.2.10) is not part of 4.5.

## 9 Joining through routers

A new node hears perhaps only a router. Rule J1 stays: it associates on
a plain link, for the join only.

- The router passes the join messages to the gateway's join server and
  the answers back (RFC 9031's join proxy; the endpoint 0x1C71 "CoJP
  relay" is reserved for it). The decision stays where it is: at the
  gateway (J2, J3).
- **Open means the gateway's whole tree.** A router announces joining
  in its beacons while its parent does. "At the gateway" (the button,
  for one node, 120 s) so also admits a node two hops away; it takes
  one beacon period per level to reach the edge and to end.
- After the join the node has its keys and its Long RD ID and
  associates like any member, with the best parent.

## 10 Keys and settings over several hops

- **Keys (K2).** The join server already sends each node the next key
  pair by unicast; over several hops that is a downlink (D1). A router,
  as an FT, opens with both pairs and seals to each child with the Key
  Index that child last used — as the gateway does in the grace time.
  So no "switch now" has to reach every router at the same moment.
- **Settings (C1, C2).** A leaf takes what it needs from its FT. A
  router needs the network's whole MAC configuration for its own cell
  (beacon periods, random access, airtime policies). Every node has it
  from its join (the Join Response); when the operator changes
  something, the join server sends it by unicast, acknowledged and
  repeated until the node answered — the path the key change uses. No
  configuration in beacons (C1).

## 11 Downlink after a change

Rule D1 stands: every node tells the gateway its parent (Route
Register) after a change and when the validity ends; the gateway
writes the path into each downlink; unknown or failed: flooding down
the tree. A router that moves heals the paths of its whole branch with
its one registration. Routers keep no routes.

**Built in 4.5d-1 (simulator, 2026-12-04):** as above, also on every new
association (a gateway that restarted lost its table); the hop limit
15 (the whole tree) and the validity 30 min by default, both settings.
Numbers: `doc/stack/dlc.md`, "Downlink over routers". After a gateway
restart the nodes below routers that kept their cells register only
when their validity runs out: their downlinks are flooded until then.

## 12 Many cells

- **Channel:** a router scans before it starts its cell and takes the
  quietest channel that no cell near it uses (-4 5.1.2). Band 1 has 11.
  All cells run on one frame grid (rule T3), so two cells in range on
  one channel collide — in their beacons and in their children's
  slots — and a scan of one frame per channel does not see another
  cell's sparse beacons (simulator, 4.5b: a router two levels down took
  the gateway's channel; the nodes between lost the gateway's beacons
  to its Network Beacons). So "near it" is told, not measured: its
  parent's channel, those its parent names in the route IE (its own
  parent's, its routers' — from their FT Mode requests), and those of
  the cells its PT heard in its last search. Its parent asks one child
  at a time, so two do not choose at once. Only when every channel is
  taken does it share one, the quietest; the scan's map of busy
  subslots and the check before each window (-4 5.1.3, built) then do
  what they can.
  **4.5c (the user 2026-12-04):** told is not enough — two routers of
  different branches (cousins) know nothing of each other; in a hall of
  30 two pairs took one channel each and the five nodes at the far end
  heard only destroyed beacons. So a new router also measures every
  channel for one Cluster Beacon period (2 s, in frames its PT does not
  use) before it chooses: any cell beaconing in range shows. Its cell
  starts about 20 s later. Two routers appointed within the same 20 s
  can still meet; then the next point keeps their beacons apart.
- **Draw, don't align** (rule N1, the user 2026-12-04): a router's
  beacon frame, the offset of its frames to its parent's (whole
  subslots, within half a frame) and its door's phase are drawn from a
  hash of its Long RD ID — as Orchestra places a node's beacon slot by a
  hash of its address. Before, every router a quarter period after its
  parent: one level beaconed in one frame, and two cells on one channel
  destroyed each other's beacons every period. Two cells that share a
  channel now meet in their beacons about once in 200 pairs.
- **Slots that lock** (4.5c): inside a cell the periods are multiples
  of each other (the plan needs it), so between two cells on one channel
  a pair of slots that meets once meets every period (1 in 300 pairs of
  1-s children). A parent whose child's uplinks keep failing while it
  is heard well moves that child (-4 5.4.3): two failed or repeated
  uplinks in a row, a new slot drawn at random among the free ones, the
  old one served until the child is heard in the new one. Simulator:
  an interferer on one node's uplink every period — moved after two,
  the link held, nothing lost.
- **One radio:** while a router talks to its parent it is not in its
  own cell; its parent's slot wins, its frame keeps that block free.
- **Time:** each cell has its own frame. A router runs it at its
  parent's clock rate and starts it where it chose; a new parent
  changes the rate, not the start. Orphaned, it runs on at its last
  rate, re-anchored every 100 ms as before (the radio's HARQ timing
  counts from the anchor), and its children follow it as before.
- **A cell can change its channel while it runs** (section 17): the
  beacon announces the next channel, the nodes that sleep are told by
  unicast, all change at the same frame.

How the two roles share one radio in the code (two MAC instances
behind one arbiter, or one instance with both states) is decided when
the rules above are.

## 13 What it costs a node that sleeps

In a working cell: nothing new. The mesh costs it only when its parent
is lost:

- the answers it did not get (3 uplinks),
- one beacon wait on its backup's channel (≤ 2 s receiving), or a full
  search (22 s receiving a pass; the datasheet's 47 mA),
- one association.

That is why the hold (5), the backups (6), "do not look around" (7)
and the growing pauses (6) are as they are. To be measured on a Thingy
and written into `doc/node/power.md`.

## 14 Settings

New keys, all runtime settings with safe ranges (C2); `mesh.own_cost`
and `mesh.scan_interval_s` are per node, set by its application, the
others the network's.

| Key | Default | Range | Higher means |
|---|---|---|---|
| `mesh.own_cost` | 0 | 0–255 | this node is less likely to route (255: never) and, as a router, less likely chosen |
| `mesh.routers_per_parent` | 3 | 0–8, at most `assoc.max_children` | more routers per cell: more reach and spares in use, more cells on the air |
| `mesh.router_max_cost` | 64 | 8–254 | nodes further out or on worse links may route: a deeper tree (8 per perfect hop), a longer "no route" wait (2 s per 8) |
| `mesh.cost` | quality | quality, hops | — (section 3) |
| `mesh.router_idle_s` | 300 | 60–65535 | a router without a child keeps its cell longer before it gives the role back (choice b, 4.5b) |
| `mesh.orphan_hold_s` | 60 | 0–600 | children ride out longer gaps, but wait longer for a parent that will not come back |
| `mesh.scan_interval_s` | 0; routers 300 | 0, 60–86400 | (0: never) a better parent is found later; less receiving, fewer of a router's own windows missed |
| `mesh.move_gain` | 12 | 0–64 | fewer moves: the other path must be this much cheaper (8 = one transmission) |
| `mesh.move_after_s` | 600 | 60–86400 | a slightly better path is taken later |
| `mesh.start_jitter_s` | 5 | 0–60 | a calmer start after a power cut, a slower one |
| `mesh.search_pause_max_s` | 600 | 0–86400 | a lost node receives less, and comes back later |

Keys that exist and matter here: `beacon.cluster_period_ms` (how fast
a loss is noticed and a backup answers), `loss.max_missed`,
`keepalive.ul_period_s`, `rach.every_frames`, `assoc.max_children`,
`beacon.rel_quality_db`, `beacon.count_to_trigger`,
`airtime.router.repetition`.

Three networks, as examples of what the keys do — not built-in
profiles:

| | Fast healing | Low energy (the defaults) | Large and quiet |
|---|---|---|---|
| Cluster beacon | 0.5 s | 2 s | 4 s |
| Hold | 10 s | 60 s | 300 s |
| Look around (routers) | 60 s | 300 s | 3600 s |
| A node that listens notices a lost parent after | 1.5 s | 6 s | 12 s |
| … and is back with a backup after about | 2–3 s | 9 s | 17 s |
| Beacons of one cell | about 0.2 % of a channel | 0.06 % | 0.04 % |

## 15 How it is tested

**Simulator first.** It has positions, path loss per pair and blocked
links (`doc/stack/sim.md`); its 16 nodes were raised to 64 (4.5a). One scenario
per row of section 8 and per rule of section 4, each with numbers:

| Scenario | Measured |
|---|---|
| A line of 5 and a grid of 30, switched on together | time until every node reports; requests refused or collided |
| 30 nodes that may route in one room, and 30 spread over a hall, with 2, 3 and 4 routers per parent | how many become routers, how evenly they are spread, whether any node is left without a parent |
| A node out of every router's range, with and without a member near it that listens and may route | it asks, a member is appointed, it joins; the tries and the time; listed under Problems when nobody can |
| A router unplugged, its parent's limit reached | the parent appoints a spare; its children are back; an unused router gives the role back, then a needed one is made |
| A router dies, another is in range | time without data per node; messages lost; no child of a held cell searches |
| A router dies, none in range | the branch lets go level by level after the hold |
| The gateway restarts (10 s, 60 s, on another channel) | who notices; time until all report again |
| A router loses the gateway while only its own branch is in range | no loop; "no route" for 16 s; then the right parent |
| A stale cost forced by hand | the loop is caught and broken; the counter shows it |
| A better parent appears; two equal ones with a noisy signal | one move; no swinging |
| A link drops to 40 % delivery while its beacons are still heard | the node leaves it; time and blocks until then |
| A new node joins two hops away; joining open and closed | it joins; it does not when closed |
| Keys changed, a setting changed, with routers | every node and router has them; no link breaks |
| The gateway is gone for a day | the receiving time of a node that sleeps |

Built (4.5c-1): a router dies with another in range and with none,
the gateway restarts after 10 s, after 60 s and on another channel.
Built (4.5c-2): "no route" down two routers without traffic, a better
parent appears, two equal parents with fading, a router's own uplink
back. Numbers in section 8.

**Boards after that**, for what only radios show: two roles on one
radio with real clocks, the channel switch, the timing of a cell under
a parent. Thingy 2 (USB power) is the router, Thingy 1 the leaf. On a
desk everything hears the gateway, so the bench needs a way to keep
Thingy 1 from it (a development-only list of FTs a node ignores, or
distance) — to be chosen then.

## 16 Not in 4.5

An own cost that changes while the node runs (A1); the Neighbouring
IE; nodes that move all the time (5.7 is used only to settle on a
better parent); group and broadcast traffic (M1); software update
(7.1).

## 17 Decided, and still to decide

Decided by the user 2026-12-03:

- **Who routes** (section 1): written up with the user's yes; the
  children per parent are a setting (`assoc.max_children`).
- **The hold** (section 5): yes, as a setting (`mesh.orphan_hold_s`).
- **No power source in the stack** (Words, sections 1, 7): "you mix up
  application and stack logic"; a cost instead — "a node with high cost
  should not become a router node".
- **Joining** (section 9): open at a gateway means open in its whole
  tree — "correct, that's important".
- **Cost** (section 3): the formula is a setting, as rule A1 already
  says; not asked again.
- **Taking children** (section 2): on the next parent's word, not the
  gateway's.
- **Loops** (section 4): the four rules, with cost 255 as "no route" —
  "ok".
- **Routers per parent** (section 1): "a setting of its own, this
  depends also on the settings of max children": `mesh.routers_per_parent`,
  never above `assoc.max_children`, the two checked together.

- **A cell changes its channel without a break** (section 12): in
  4.5, not a restart first — the user: "why not seamless? we do now
  something, which we have to change after?" The standard carries it:
  an FT re-measures its channel while it runs (scanStatusValid, 300 s;
  built) and should choose again when 80 % of the subslots are busy
  (CHANNEL_LOADED, -4 5.1.2); the Cluster Beacon says "the next period
  is on channel c" (Next Cluster Channel, -4 6.4.2.3). So: the FT
  announces the move in its beacons for some periods, tells the nodes
  that sleep by unicast in their slots, and all change at the same
  frame; slots, keys and time stay. A node that missed it finds its
  parent as after a loss (section 6).

- **QoS, and the acknowledgement from end to end:** the application
  chooses QoS 0 (best effort) or 1 (exactly once) per message, as the
  earlier product did; QoS 1 is carried by the standard's CVG ARQ
  (service type 4, -5 6.2.10: the receiving CVG's feedback, repeats
  until it came, a lifetime, duplicates dropped — built already). The
  reason, in the earlier product's words: over several hops a hop's
  acknowledgement "is false confidence". Unicast only. The last step
  of 4.5 — "yes".
- **Events kept until the cloud confirmed each** (a ring in flash, a
  few in flight, repeated until confirmed, across restarts and outages;
  what a full ring dropped is counted): in 4.5 too, in the node
  application, not in the stack — "yes" (read as: part of 4.5).

- **Idle routers give the role back** (4.5b, section 1): a router
  without a child for `mesh.router_idle_s` (300 s) re-associates as PT
  only; its parent then makes routers on need only — the user: "yes b"
  (proposed by Claude after the first hall run: 14 of 19 routers had no
  child).
- **A router's channel is told, not measured** (4.5b, section 12): its
  parent names the channels near it in the route IE; proposed by Claude
  after the hall run lost nodes to two cells on one channel.
- **"Route for me" names nobody** (4.5b, section 1): a broadcast that
  every member listening always passes on, the parent chooses — the
  user: "1a" (proposed by Claude: a searching receiver does not get the
  members' HARQ uplinks, so the asking node cannot learn whom to name).
- Claude's, in building it (4.5b): one router per asking node; at its
  limit the parent waits until a router without children gives the role
  back, instead of taking it from one (the first draft's "need beats
  spare" — with idle routers giving the role back it costs at most
  `mesh.router_idle_s`, and the parent needs no child counts of its
  routers); an appointment lapses after `keepalive.forget_after` UL
  periods, not a fixed 30 s; which members listen always is their
  airtime policy, the selector is told who may route (the gateway's
  application gets such a policy with 4.5g).

- **Draw, don't align** (4.5c, sections 6 and 12): what does not have
  to coincide is drawn from a hash of the Long RD ID or at random — the
  user, 2026-12-04: "it sounds like bad design when things align too
  easy … most things are random based, e.g. the MAC address" (rule N1).
- **A new router measures each channel 2 s** (section 12) — the user,
  2026-12-04, "yes", after cousins on one channel cut off a hall's end.
- **A slot that keeps failing is moved** (section 12, -4 5.4.3) — the
  user, 2026-12-04, "yes".
- Claude's, in building it (4.5c): a slot that repeats with the door
  (its period a multiple of the door's) never sits in a door frame or
  the frame after — there a child's random access and its answer go, and
  a router giving its role back while it keeps its slot could otherwise
  never send its request (the two met every period); a last-minute scan
  planned before a new slot existed moves off it; a Cluster Beacon
  window planned before T2 re-anchored the grid is planned again (its
  guard grew with the older anchor and it opened too late); random
  access while the PT keeps its slot keeps off that slot.
- **The PT's claims are subslots**, not whole frames as T3 a first said
  (whole frames would hide about a quarter of the parents for good) —
  proposed by Claude while building 4.5c-1, the user 2026-12-04: "ok".
- **The lost parent's channel first in every pass** (section 6) — the
  user 2026-12-04, "ok" (proposed by Claude after the gateway restart
  scenario).
- **Routers follow their parent's beacons** (CB_M 0; rule L1, section 5)
  — the user 2026-12-04, "yes" (proposed by Claude: the cost travels
  only in beacons, and a router two levels down never heard it change).
- **Only routers look around** (section 7) — the user 2026-12-04, "yes"
  ("3.5mA is huge for a battery device"); leaves never.
- Claude's, in building 4.5c-2: a child's HARQ answer goes in its
  block's DL part (from the reception's end, a child 25 µs late after
  its router took a new parent's rate was answered a subslot late); the
  room a router keeps for its parent's beacon is the window, the radio's
  gap and a subslot either side; SDUs flushed with an association wait
  for the next one within their lifetime (`doc/stack/dlc.md`); the
  stale-cost scenario of the plan became "its own uplink back" (a loop
  cannot come from looking around).
- **A router keeps its last cost during its own move** (section 7, a
  few seconds): "no route" would send the routers below it with a
  backup away for nothing; a move that fails is a loss (section 5) —
  the user 2026-12-04, "yes keep" (proposed by Claude).
- Claude's, in building it (4.5c-1): a router without a parent keeps
  re-anchoring its clock at its last rate (its children's answers had
  slipped a subslot); a restarted cell starts with neither the old
  channel nor the old let-go.

Nothing is left to decide here. The rules are recorded in
`doc/architecture.md` (E1, L1, H1, F1, Q1; A1 reworded: a cost, no
power source), the steps in the plan (4.5a–g).
