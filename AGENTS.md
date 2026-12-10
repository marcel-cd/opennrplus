# AGENTS.md

OpenNR+ monorepo — DECT NR+ mesh for Zephyr. See `README.org` for the
layout and `doc/architecture.org` for the design. Each firmware has its
own CLAUDE.md with its rules (`firmware/node/`, `firmware/gateway/`),
and so has `cloud/`; they apply when working there.

The tools come from the setup folder (`make setup`, `setup/`; versions in
`setup/versions` and `setup/west.yml`), never from the host's Python or
an SDK installed elsewhere.

## Rules

- **Never commit without an explicit instruction** in the immediately
  preceding user message. "Continue", "do it" or plan approval
  authorize the change, not the commit. Propose the message, ask, wait.
- **Never flash a board yourself** unless the user approved that
  specific flash in the preceding message.
- **The Nordic modem firmware (`mfw-nr+*`) never goes into git.** Its
  licence forbids open distribution. `.gitignore` covers it; don't
  `git add -f` it, don't copy it into a firmware directory.
- **Documentation lives in `doc/` only** (index: `doc/README.org`): one
  topic folder per area (`node/`, later `gateway/`, …). Component
  READMEs only say what their folder is. Don't create other docs folders.
  `doc/private/` is gitignored: local-only documents, never committed,
  never referenced from tracked files.
- **Small files, clean architecture.** One responsibility per file; a
  module is a folder with its public header(s) and a few focused `.c`
  files. Target ≤ 300 lines, hard limit 400 per `.c` / `.h` (also tests
  and tools). Oversized files are split when they are touched.
- **No submodules.** `firmware/stack/`, `firmware/tybus/` and
  `proto/` are plain directories, used by several firmwares.
- **Cross-project changes go in one commit** (e.g. a stack change
  together with the node and gateway code using it). A change in
  `firmware/stack/` or `firmware/tybus/` affects every firmware —
  build all of them.
- **Implementation choices are binding:** `doc/architecture.org`,
  "Implementation choices" (S1, R1, …). Follow them; a change needs an
  explicit decision recorded there. Cite the rule ID in code comments.
- **Release 2 compliance.** On-air formats and procedures follow
  ETSI TS 103 636-4/-5 V2.x. Cite the clause in code comments when
  implementing a field or procedure. Where the spec leaves a choice to
  the implementation, say so in the comment.
- **No Nordic sample code in the tree.** NCS samples are under
  LicenseRef-Nordic-5-Clause; read them for reference, write our own.
- **Licence header** on every source file:
  `SPDX-License-Identifier: Apache-2.0` plus the copyright line
  `SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>`
  (`firmware/tybus/`: 2025-2026).
- **Tags are prefixed** per project: `node/<semver>`,
  `gateway/<semver>`, `cloud/<semver>`.
