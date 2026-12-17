// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { dbm, num, sec, snrDb } from '../../lib/diag.js';
import { hex16, hex32 } from '../../lib/format.js';
import { gatewayName } from '../../lib/nodes.js';
import { parentName } from '../../lib/uplink.js';
import { Card, Fact, Facts, Hint } from '../ui/Page.js';
import type { NodeLiveProps } from './types.js';

/** Where its messages go (TS 103 636-4 5.1.4, 6.4.3.2). */
export function NodeRouting({ node, live, net, up, hops, routes, kids }: NodeLiveProps) {
  const mac = sec(live, 'mac');
  const sync = sec(live, 'sync');
  const cost = num(sync, 'routeCost') ?? num(mac, 'routeCost');
  const parent = up.router || up.gateway ? parentName(up) : 'its parent';
  return (
    <Card
      title="Routing"
      hint="Where its messages go. A node picks its parent by route cost, then by signal; a message goes up hop by hop to the gateway, the sink."
    >
      <div style={{ display: 'flex', gap: 8, alignItems: 'center', flexWrap: 'wrap' }}>
        {kids.length > 0 && (
          <>
            <span className="chip" style={{ borderStyle: 'dashed' }}>
              {kids.map((k) => k.name).join(', ')}
            </span>
            <span aria-hidden="true">→</span>
          </>
        )}
        <span className="chip">
          <b>{node.name}</b>
          {routes && <Hint>router</Hint>}
        </span>
        <span aria-hidden="true">→</span>
        <span className="chip" style={{ borderColor: 'var(--accent)' }}>
          <b>{parent}</b>
          {up.router && <Hint>router</Hint>}
        </span>
        <span aria-hidden="true">→</span>
        {up.router && up.gateway && (
          <>
            <span className="chip">{gatewayName(up.gateway)}</span>
            <span aria-hidden="true">→</span>
          </>
        )}
        <span className="chip" style={{ borderStyle: 'dashed' }}>
          this cloud
        </span>
      </div>
      <Facts>
        <Fact k="Parent">
          {parent} · Long RD ID <span className="mono">{hex32(num(mac, 'ftLongId'))}</span>, short{' '}
          <span className="mono">{hex16(num(mac, 'ftShortId'))}</span>
        </Fact>
        <Fact k="Hops to the sink">{hops ?? '—'}</Fact>
        <Fact k="Route cost">
          {cost == null ? (
            '—'
          ) : (
            <>
              {cost} <Hint>· its parent's, from the beacon's Route Info IE</Hint>
            </>
          )}
        </Fact>
        <Fact k="Other parents heard">
          {Math.max(0, (num(sync, 'candidates') ?? 1) - 1)}{' '}
          <Hint>· FTs of this network in its last search</Hint>
        </Fact>
        <Fact k="Network ID">
          <span className="mono">{net ? hex32(net.networkId) : '—'}</span>
        </Fact>
        <Fact k="Its own Short RD ID">
          <span className="mono">{hex16(num(mac, 'shortId'))}</span>
        </Fact>
      </Facts>
      <span className="ref">
        TS 103 636-4 4.2.3 (identities), 5.1.4 (choosing an FT), 6.4.3.2 (Route Info IE)
      </span>
    </Card>
  );
}

/** The physical connection to its parent. */
export function NodeRadioLink({ live, child, up }: NodeLiveProps) {
  const mac = sec(live, 'mac');
  const sync = sec(live, 'sync');
  return (
    <Card title="Radio link" hint="The physical connection to its parent.">
      <Facts>
        <Fact k="Channel">
          {num(mac, 'carrier') ?? '—'} <Hint>· band 1, 1880–1900 MHz</Hint>
        </Fact>
        <Fact k="Speed">
          MCS {num(mac, 'mcs') ?? '—'} <Hint>· from the gateway's Association Response</Hint>
        </Fact>
        <Fact k="Transmit power">{`${num(mac, 'txPowerDbm') ?? '—'} dBm`}</Fact>
        <Fact k="Signal ↓">
          <span className="mono">{dbm(num(sync, 'rssi_2'))}</span>{' '}
          <Hint>· RSSI-2 of the beacons it hears</Hint>
        </Fact>
        <Fact k="Signal ↑">
          <span className="mono">{dbm(num(child, 'rssi_2'))}</span>{' '}
          <Hint>
            · as its parent hears it{up.router ? '; a router does not report it yet' : ''}
          </Hint>
        </Fact>
        <Fact k="Margin (SNR)">
          {snrDb(num(child, 'snr'))} <Hint>· comfortable above 10 dB at MCS 3</Hint>
        </Fact>
      </Facts>
      <span className="ref">
        RSSI-2 and SNR: the PHY's measurements (TS 103 636-3); TS 103 636-4 6.2.1 (physical header:
        TX power, MCS)
      </span>
    </Card>
  );
}
