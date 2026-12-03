// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { Card, Hint, Page } from '../../components/ui/Page.js';
import { useProblems } from '../../hooks/useProblems.js';

/** What needs a look, and what to check first (plan 6.3f). */
export function ProblemsPage() {
  const problems = useProblems();
  return (
    <Page
      title="Problems"
      sub="Worked out from what the gateways and nodes report; each says what to check first."
    >
      {problems.length === 0 ? (
        <section className="banner ok">
          <b>No open problems</b>{' '}
          <span>· every gateway is online and every node reported within its interval.</span>
        </section>
      ) : (
        problems.map((p) => (
          <Card
            key={p.id}
            title={
              <span style={{ color: p.tone === 'err' ? 'var(--err)' : 'var(--warn)' }}>
                {p.title}
              </span>
            }
            aside={
              <Link to={p.to} params={p.params}>
                Open
              </Link>
            }
          >
            <span>{p.detail}</span>
            <Hint>Check: {p.check}</Hint>
          </Card>
        ))
      )}
      <Card muted title="What shows up here">
        <ul
          style={{ margin: 0, paddingLeft: 20, display: 'flex', flexDirection: 'column', gap: 6 }}
        >
          <li>
            <b>A gateway is offline</b> — no status for more than two minutes.
          </li>
          <li>
            <b>A node is silent</b> — no reading for three of its intervals.
          </li>
          <li>
            <b>A node waits for approval</b> — it asked to join and nobody decided yet.
          </li>
          <li>
            <b>Battery low</b> — a node below 3.5 V that is not charging.
          </li>
          <li>
            <b>The network keys are changing</b> — and some nodes are not on the new ones yet.
          </li>
          <li>
            <b>Different settings</b> — the gateways were built with different settings files.
          </li>
        </ul>
      </Card>
    </Page>
  );
}
