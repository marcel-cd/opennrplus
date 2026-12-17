// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { DiagLive } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { bool, macState, num, sec } from '../../lib/diag.js';
import { hex16, hex32 } from '../../lib/format.js';
import { Card, Fact, Facts, Hint } from '../ui/Page.js';

/** The radio in the role FT, live (TS 103 636-4 4.2.3, 5.1, 5.2). */
export function GatewayRadio({
  radio,
  networkId,
}: {
  radio: DiagLive | undefined;
  networkId: number | null;
}) {
  const mac = sec(radio, 'mac');
  return (
    <Card
      title="Radio (FT)"
      hint="The nRF9151 runs the DECT NR+ stack as FT: it sends beacons, gives the nodes their airtime and keeps time for the whole cluster."
    >
      <Facts>
        <Fact k="State">{macState(num(mac, 'state'))}</Fact>
        <Fact k="Network ID">
          <span className="mono">{hex32(networkId)}</span>
        </Fact>
        <Fact k="Long RD ID">
          <span className="mono">{hex32(num(mac, 'longId'))}</span>{' '}
          <Hint>· its address in the network</Hint>
        </Fact>
        <Fact k="Short RD ID">
          <span className="mono">{hex16(num(mac, 'shortId'))}</span>{' '}
          <Hint>· picked at random, in every physical header</Hint>
        </Fact>
        <Fact k="Route cost">
          0 <Hint>· it is the sink</Hint>
        </Fact>
        <Fact k="Speed">{`MCS ${num(mac, 'mcs') ?? '—'}`}</Fact>
        <Fact k="Transmit power">{`${num(mac, 'txPowerDbm') ?? '—'} dBm`}</Fact>
        <Fact k="Children">{`${num(mac, 'children') ?? '—'} of ${num(mac, 'childrenMax') ?? '—'}`}</Fact>
        <Fact k="Frame counter">
          {num(mac, 'frame')?.toLocaleString('en-GB') ?? '—'}{' '}
          <Hint>· frames of 10 ms since it started</Hint>
        </Fact>
        <Fact k="Network keys">{`key index ${num(mac, 'keyIndex') ?? '—'}`}</Fact>
      </Facts>
      <span className="ref">TS 103 636-4 4.2.3 (identities), 5.1 and 5.2 (beacons), 6.4.3.1</span>
    </Card>
  );
}

/** Its channel and its frame map (fmap.c), live. */
export function GatewayChannel({ radio }: { radio: DiagLive | undefined }) {
  const mac = sec(radio, 'mac');
  const fm = sec(radio, 'fmap');
  return (
    <Card
      title="Channel and frame"
      hint="At its start the radio measures each channel of band 1 for a frame and takes the quietest; a subslot counts as free at or below −85 dBm."
    >
      <Facts>
        <Fact k="Channel">{num(mac, 'carrier') ?? '—'}</Fact>
        <Fact k="Its measurement">{bool(mac, 'scanValid') ? 'done at start' : 'none yet'}</Fact>
        <Fact k="Frame">
          {fm ? `${num(fm, 'blocks')} blocks of ${num(fm, 'pitch')} subslots` : '—'}
        </Fact>
        <Fact k="Beacon area">{fm ? `subslots 0–${(num(fm, 'beaconLen') ?? 1) - 1}` : '—'}</Fact>
        <Fact k="Random access window">
          {fm
            ? `subslots ${num(fm, 'doorStart')}–${(num(fm, 'doorStart') ?? 0) + (num(fm, 'doorLen') ?? 1) - 1}`
            : '—'}
        </Fact>
        <Fact k="Answers">{fm ? `block ${num(fm, 'respBlock')}` : '—'}</Fact>
        <Fact k="Guard">{fm ? `${num(fm, 'guard')} subslots` : '—'}</Fact>
      </Facts>
      <Link to="/network/airtime">The frame drawn, and who has which slot</Link>
      <span className="ref">TS 103 636-4 5.1.2 (channel selection), 4.3 (frame)</span>
    </Card>
  );
}

function C({ label, v, note }: { label: string; v: number | null; note?: string }) {
  return (
    <div>
      <span className="hint">{label}</span>
      <br />
      <b>{v ?? '—'}</b> {note && <span className="hint">· {note}</span>}
    </div>
  );
}

/** The radio's counters since it started. */
export function GatewayCounters({ radio }: { radio: DiagLive | undefined }) {
  const m = sec(radio, 'macStats');
  const d = sec(radio, 'data');
  const n = sec(radio, 'net');
  return (
    <Card title="What the radio did" hint="Since the radio started.">
      <span style={{ fontWeight: 600 }}>MAC: the air</span>
      <div className="counters">
        <C label="Frames sent" v={num(m, 'tx')} note="beacons too" />
        <C label="Frames received" v={num(m, 'rx')} />
        <C label="Data in nodes' slots" v={num(d, 'rx')} />
        <C label="Data by random access" v={num(d, 'raRx')} />
        <C
          label="Data sent to nodes"
          v={num(d, 'tbs')}
          note={`${num(d, 'acked') ?? '—'} acknowledged`}
        />
        <C label="Keep-alives heard" v={num(d, 'keepalive')} />
        <C
          label="Associations"
          v={num(m, 'assocReq')}
          note={`${num(m, 'assocOk') ?? '—'} accepted`}
        />
        <C label="Channel scans" v={num(m, 'scans')} />
      </div>
      <span style={{ fontWeight: 600 }}>DLC and network: the messages</span>
      <div className="counters">
        <C label="Messages in" v={num(n, 'in')} />
        <C label="Messages out" v={num(n, 'out')} />
        <C label="Put together from parts" v={num(n, 'segIn')} />
        <C label="Dropped" v={num(n, 'discarded')} />
        <C label="Wrong MIC" v={num(m, 'secErr')} />
        <C label="Replays refused" v={num(m, 'replay')} />
      </div>
      <span className="ref">TS 103 636-4 (MAC) · TS 103 636-5 (DLC, CVG)</span>
    </Card>
  );
}
