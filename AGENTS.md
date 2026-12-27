# AGENTS.md

OpenNR+ monorepo — DECT NR+ mesh for Zephyr. See `README.org` for the
layout and `doc/architecture.org` for the design. Each part has its own
AGENTS.md with its rules (`firmware/gateway/`, `cloud/`, an app's folder
in `apps/`); they apply when working there. The
CLAUDE.md files only point here, for Claude Code. `simulator/` is the
simulator as a program (`doc/simulator/engine.org`): it compiles the
stack's portable code, so a stack change is checked there too
(`make -C simulator/engine check test`).

The tools come from the setup folder (`make setup`, `setup/`; versions in
`setup/versions` and `setup/west.yml`), never from the host's Python or
an SDK installed elsewhere. Every folder that builds has `make help`.

## Two kinds of work

- **An app** (`apps/<name>/`, made with `make new-app NAME=<name>`; or in
  a repository of its own, `DIR=<folder>`): its own AGENTS.md has the
  rules. Nothing outside the app's folder changes;
  the stack is used through its public headers
  (`firmware/stack/include/onrp/`), the shared build in `apps/` as it is.
- **OpenNR+ itself** (everything else, `apps/sensor/`, `apps/demo/` and the shared
  build in `apps/` too): the rules for OpenNR+ itself below.

## Rules for every change

- **Never commit without an explicit instruction** in the immediately
  preceding user message. "Continue", "do it" or plan approval
  authorize the change, not the commit. Propose the message, ask, wait.
- **Never flash a board yourself** unless the user approved that
  specific flash in the preceding message.
- **The Nordic modem firmware (`mfw-nr+*`) never goes into git.** Its
  licence forbids open distribution. `.gitignore` covers it; don't
  `git add -f` it, don't copy it into a firmware directory.

## Rules for OpenNR+ itself

- **`doc/` is for people who build with OpenNR+** (index:
  `doc/README.org`, the website shows the same): what a thing does, how to
  use it, what you see — as short as it can be, in plain words. No plan
  numbers, rule IDs, dates of decisions or measurements, no comparisons
  with other stacks, nothing about how OpenNR+ was developed. Naming
  another document means linking it.
- **The API pages are the headers' documentation comments**
  (`firmware/stack/include/onrp/`, Doxygen's form; `make -C doc api` makes
  `doc/node/api.org` and `doc/gateway/sink-api.org` from them): written
  for someone who has only that entry in front of them. For every
  parameter: what may be given, where the value comes from, what a wrong
  one returns. Every errno the function can return has its `@retval`,
  with what to do then. Limits as numbers (octets, seconds), with the
  setting that holds them. Read the implementation before writing one;
  nothing that the code does not do.
- **The design records are in `doc/private/`**, not in git: the
  architecture with the binding implementation choices, the specifications
  of the stack, the host link and the cloud, the measurement logs, the
  plans. A code comment or an AGENTS.md that cites `doc/<path>` not found
  in `doc/` means `doc/private/<path>` (`doc/stack/mac.org`,
  `doc/architecture.org`, `doc/open-tasks/…`). Work on OpenNR+ itself keeps them
  up to date as before; they never go into `doc/` or onto the website.
- **Documents are Org mode** (`.org`, read in Emacs), never Markdown —
  READMEs too (`README.org`), `doc/private/` as well; only `CLAUDE.md`,
  `AGENTS.md` and `SECURITY.md` stay Markdown (the tools expect them;
  GitHub lists a security policy only under that name):
  `#+OPTIONS: ^:{}` on top, tables only as wide as a screen (else a
  description list `- term :: text`), links to headings by title
  (`[[*Heading]]`). `make -C doc html` makes the HTML pages
  (`doc/build/html/`, also what the cloud serves); check a page there
  before calling a document done.
- **Small files, clean architecture.** One responsibility per file; a
  module is a folder with its public header(s) and a few focused `.c`
  files. Target ≤ 300 lines, hard limit 400 per `.c` / `.h` (also tests
  and tools). Oversized files are split when they are touched.
- **No submodules.** `firmware/stack/`, `firmware/tybus/`,
  `firmware/join/` and `proto/` are plain directories, used by several
  firmwares.
- **Cross-project changes go in one commit** (e.g. a stack change
  together with the node and gateway code using it). A change in
  `firmware/stack/`, `firmware/tybus/` or `firmware/join/` affects
  every firmware that uses it — build all of them.
- **Implementation choices are binding:** `doc/architecture.org`,
  "Implementation choices" (S1, R1, …). Follow them; a change needs an
  explicit decision recorded there. Cite the rule ID in code comments.
- **Code never cites a plan**: no plan, group or task numbers ("plan
  4.12", "(7.1c)", "task 3.2") and no `doc/private/open-tasks/` in code,
  comments, Kconfig, proto or test names. Plans are deleted when their
  tasks close. A comment says what the code does and why, and cites what
  lasts: the rule ID, the spec clause, the design record.
- **Release 2 compliance.** On-air formats and procedures follow
  ETSI TS 103 636-4/-5 V2.x. Cite the clause in code comments when
  implementing a field or procedure. Where the spec leaves a choice to
  the implementation, say so in the comment.
- **Every input a stranger can reach has a hostile test.** Before a new
  message, field or request that comes over the radio, the LAN or a page is
  built: who can send it, what it changes, what proves the sender (the list:
  `doc/security.org`, "Every input from outside"). With it goes a test that
  sends it without that proof (forged, recorded and played again, too many,
  too slow) and sees that nothing changes and an honest sender still gets
  through.
- **A reader of octets from outside gets random input too**: a target in
  its part's `tests/fuzz/` (the gateway host: `host/test/fuzz/`; the
  README there), with what must hold whatever the octets are. A fault it
  finds: the fix, a unit test, the input kept as `fixed-<what>`.
- **The checks of the PC before a push**, as GitHub's Check runs them:
  `make rules` and `make analyze` at the top, the tests with the
  sanitizers (`make test SAN=1` in `firmware/stack` and `firmware/join`,
  `make host-test SAN=1` in `firmware/gateway`, `make check test SAN=1` in
  `simulator/engine`), the kept random inputs (`make fuzz FUZZ_SECONDS=0`,
  `make host-fuzz FUZZ_SECONDS=0`). A report of a sanitizer or the
  analyzer is a fault to fix, not to switch off.
- **No Nordic sample code in the tree.** NCS samples are under
  LicenseRef-Nordic-5-Clause; read them for reference, write our own.
- **Licence header** on every source file:
  `SPDX-License-Identifier: Apache-2.0` plus the copyright line
  `SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>`
  (`firmware/tybus/`: 2025-2026).
- **Tags are prefixed** per project: `node/<semver>` (the demo app,
  `apps/demo/`), `gateway/<semver>`, `cloud/<semver>`.
