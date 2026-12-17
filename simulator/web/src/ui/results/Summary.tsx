// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// A report's summary (reports delivered, latency, nodes linked, the time
// until every node had its way, routers, depth), its limits, its findings
// in the engine's words, and each channel's load.

import type { Channel, Expect, Finding, Summary } from '../../run/events';
import { limitLabel } from '../../scenario/edit-steps';
import { fmtLat, fmtPm, fmtUp, plural } from '../format';

export function Cards({ s }: { s: Summary }) {
  return (
    <div className="cards">
      <div className="card kpi">
        <span className="label">Reports delivered</span>
        <span className="v">
          {s.delivered} <span className="u">of {s.sent}</span>
        </span>
        <span className="hint">
          {fmtPm(s.delivered_pm)}; {s.lost} lost
          {s.dup > 0 ? `, ${plural(s.dup, 'copy', 'copies')} again` : ''}
        </span>
      </div>
      <div className="card kpi">
        <span className="label">Latency, half within</span>
        <span className="v">{fmtLat(s.lat_p50)}</span>
        <span className="hint">
          95 % within {fmtLat(s.lat_p95)}, the longest {fmtLat(s.lat_max)}
        </span>
      </div>
      <div className="card kpi">
        <span className="label">Nodes linked</span>
        <span className="v">
          {s.linked} <span className="u">of {s.nodes}</span>
        </span>
        <span className="hint">Every node had its way: {fmtUp(s.up_s)}</span>
      </div>
      <div className="card kpi">
        <span className="label">Routers</span>
        <span className="v">{s.routers}</span>
        <span className="hint">The deepest node {plural(s.deepest, 'hop')} from the gateway</span>
      </div>
      <div className={`card kpi${s.problems > 0 ? ' bad' : ''}`}>
        <span className="label">Findings</span>
        <span className="v">
          {s.problems} <span className="u">{s.problems === 1 ? 'problem' : 'problems'}</span>
        </span>
        <span className="hint">{plural(s.hints, 'hint')}</span>
      </div>
    </div>
  );
}

export const OP_WORDS: Record<string, string> = {
  '>=': 'at least',
  '<=': 'at most',
  '==': 'exactly',
};

export function Limits({ limits }: { limits: Expect[] }) {
  if (limits.length === 0) return null;
  return (
    <section className="block">
      <h3>Limits</h3>
      <ul className="limits">
        {limits.map((l) => (
          <li key={`${l.what} ${l.op} ${l.limit}`} className={l.ok ? 'ok' : 'bad'}>
            <span className="mark" aria-hidden="true">
              {l.ok ? '✓' : '✗'}
            </span>
            <span>
              {limitLabel(l.what)}: {OP_WORDS[l.op] ?? l.op} {l.limit}
            </span>
            <span className="val">
              {l.value} — {l.ok ? 'holds' : 'does not hold'}
            </span>
          </li>
        ))}
      </ul>
    </section>
  );
}

export function Findings({ findings }: { findings: Finding[] }) {
  return (
    <section className="block">
      <h3>Findings</h3>
      {findings.length === 0 ? (
        <p className="hint">Nothing to say: no problem, no hint.</p>
      ) : (
        <ul className="findings">
          {findings.map((f) => (
            <li key={f.s} className={f.level}>
              <span className="badge">{f.level === 'problem' ? 'Problem' : 'Hint'}</span>
              <span>{f.s}</span>
            </li>
          ))}
        </ul>
      )}
    </section>
  );
}

export function Channels({ channels }: { channels: Channel[] }) {
  if (channels.length === 0) return null;
  return (
    <section className="block">
      <h3>Channels</h3>
      <p className="hint">How much of the time each channel was on air; above 30 % it is busy.</p>
      <ul className="channels">
        {channels.map((c) => (
          <li key={c.ch}>
            <span className="num">{c.ch}</span>
            <meter
              min={0}
              max={1000}
              low={150}
              high={300}
              optimum={0}
              value={c.busy_pm}
              aria-label={`Channel ${c.ch} on air`}
            />
            <span className="num">{fmtPm(c.busy_pm)}</span>
          </li>
        ))}
      </ul>
    </section>
  );
}
