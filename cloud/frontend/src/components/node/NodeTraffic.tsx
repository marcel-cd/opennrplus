// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { num, resetCause, sec, str } from '../../lib/diag.js';
import { ago, dur } from '../../lib/format.js';
import { Card, Fact, Facts, Hint } from '../ui/Page.js';
import type { NodeLiveProps } from './types.js';

function C({ label, v, note }: { label: string; v: number | null; note?: string }) {
  return (
    <div>
      <span className="hint">{label}</span>
      <br />
      <b>{v ?? '—'}</b> {note && <span className="hint">· {note}</span>}
    </div>
  );
}

/** Its counters since it started (the node adds them up, the cloud the rises). */
export function NodeTraffic({ live }: NodeLiveProps) {
  const d = sec(live, 'data');
  const n = sec(live, 'net');
  const m = sec(live, 'macStats');
  return (
    <Card
      title="Traffic"
      hint={`Since the node started · last round ${ago(live?.at)}${live?.approx ? ' · a round went missing, the counters may be short' : ''}`}
    >
      <span style={{ fontWeight: 600 }}>Messages (DLC and CVG, TS 103 636-5)</span>
      <div className="counters">
        <C label="Sent" v={num(n, 'out')} note={`${num(n, 'pduOut') ?? '—'} parts`} />
        <C label="Lost" v={num(n, 'lost')} />
        <C label="Received" v={num(n, 'in')} />
        <C label="Sent again" v={num(n, 'retx')} />
      </div>
      <span style={{ fontWeight: 600 }}>Radio blocks (MAC, HARQ)</span>
      <div className="counters">
        <C label="Sent" v={num(d, 'tbs')} note={`${num(d, 'acked') ?? '—'} acknowledged`} />
        <C label="NACK" v={num(d, 'nacked')} />
        <C label="Sent again" v={num(d, 'retx')} />
        <C label="Given up" v={num(d, 'failed')} />
        <C label="Received" v={num(d, 'rx')} />
        <C label="Answers missed" v={num(d, 'miss')} />
        <C label="Keep-alives" v={num(d, 'keepalive')} />
        <C label="By random access" v={num(d, 'raTx')} />
      </div>
      <span style={{ fontWeight: 600 }}>Its gateway</span>
      <div className="counters">
        <C label="Beacons heard" v={num(m, 'beacons')} note={`${num(m, 'missed') ?? 0} missed`} />
        <C label="Link lost" v={num(m, 'lost')} />
        <C label="Associations" v={num(m, 'assocOk')} note={`${num(m, 'assocRej') ?? 0} refused`} />
        <C
          label="Random access sent"
          v={num(m, 'raTx')}
          note={`${num(m, 'raNoresp') ?? 0} unanswered`}
        />
      </div>
      <span className="hint">
        Bytes and airtime used are not counted by the stack yet. NACK: the gateway got the block but
        could not decode it; the node sends it again and the gateway combines both copies (TS 103
        636-4 5.5).
      </span>
    </Card>
  );
}

export function NodeSystem({ live }: NodeLiveProps) {
  const s = sec(live, 'system');
  const y = sec(live, 'sync');
  const mv = num(y, 'batteryMv');
  return (
    <Card title="Firmware and hardware">
      <Facts>
        <Fact k="Node firmware">
          <span className="mono">{str(s, 'firmware') ?? '—'}</span>
        </Fact>
        <Fact k="Modem firmware">
          <span className="mono">{str(s, 'modemFirmware') ?? '—'}</span>{' '}
          <Hint>· Nordic's, the physical layer</Hint>
        </Fact>
        <Fact k="Last reset">{resetCause(num(s, 'resetCause'))}</Fact>
        <Fact k="Running for">{dur(num(y, 'uptimeS'))}</Fact>
        <Fact k="Battery">
          {mv ? `${(mv / 1000).toFixed(2)} V${y?.charging ? ', charging' : ''}` : '—'}
        </Fact>
      </Facts>
    </Card>
  );
}
