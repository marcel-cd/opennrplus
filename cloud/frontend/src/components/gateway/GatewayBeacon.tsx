// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { NetworkSettingsView } from '@opennrplus/shared';
import type { ReactNode } from 'react';
import { keyValue } from '../../lib/airtime.js';
import { hex16, hex32 } from '../../lib/format.js';
import { Card } from '../ui/Page.js';

function B({ v }: { v: ReactNode }) {
  return <b>{v}</b>;
}

function L({
  kind,
  t,
  clause,
  children,
}: {
  kind: string;
  t: string;
  clause: string;
  children: ReactNode;
}) {
  return (
    <div className={`layer ${kind}`}>
      <span className="t">
        {t}{' '}
        <span className="hint" style={{ fontWeight: 400 }}>
          · {clause}
        </span>
      </span>
      {children}
    </div>
  );
}

/**
 * The beacons as ft_beacon.c builds them (TS 103 636-4 5.8.2), from the
 * settings and the Network ID; unsecured (rule S1). The IDs and SFN come
 * from diagnostics when they run, else they show as fields.
 */
export function GatewayBeacon({
  settings,
  networkId,
  longId,
  shortId,
  frame,
}: {
  settings: NetworkSettingsView | undefined;
  networkId: number | null;
  longId: number | null;
  shortId: number | null;
  frame: number | null;
}) {
  const f = settings?.fixed;
  const cw = (n: string, base: number) => {
    const v = keyValue(settings, n);
    return v == null ? '—' : String(base * v);
  };
  const ms = (n: string) => {
    const v = keyValue(settings, n);
    return v == null ? '—' : `${v / 1000} s`;
  };
  const nid = networkId == null ? null : networkId >>> 0;
  return (
    <Card
      title="The beacons it sends, field by field"
      hint="A beacon tells every radio in range who this gateway is, when it sends and where to knock. Beacons are not encrypted: they carry nothing secret (rule S1)."
      aside={<span className="ref">TS 103 636-4 5.8.2, 6.2, 6.3, 6.4</span>}
    >
      <div className="row">
        <div className="stack" style={{ gap: 8 }}>
          <span style={{ fontWeight: 600 }}>
            Cluster beacon <span className="hint">· every {ms('beacon.cluster_period_ms')}</span>
          </span>
          <L kind="phy" t="Physical header" clause="PLCF type 1, 40 bits, 6.2.1">
            <span className="fld">
              Short Network ID{' '}
              <B
                v={
                  nid == null
                    ? '—'
                    : `0x${(nid & 0xff).toString(16).toUpperCase().padStart(2, '0')}`
                }
              />{' '}
              · Transmitter Short RD ID <B v={hex16(shortId)} /> · TX power{' '}
              <B v={`${keyValue(settings, 'radio.tx_power_dbm') ?? '—'} dBm`} /> · DF MCS{' '}
              <B v={f?.mcs ?? '—'} />
            </span>
          </L>
          <L kind="mac" t="MAC Header Type" clause="6.3.2">
            <span className="fld">
              version <B v="0" /> · MAC security <B v="00 not used" /> · type <B v="0001 Beacon" />
            </span>
          </L>
          <L kind="mac" t="Beacon header" clause="6.3.3.2">
            <span className="fld">
              Network ID (24 MSB){' '}
              <B
                v={
                  nid == null ? '—' : `0x${(nid >>> 8).toString(16).toUpperCase().padStart(6, '0')}`
                }
              />{' '}
              · Transmitter Long RD ID <B v={hex32(longId)} />
            </span>
            <span className="hint">
              The last 8 bits of the Network ID travel in the physical header.
            </span>
          </L>
          <L kind="ie" t="Cluster Beacon IE" clause="6.4.2.3">
            <span className="fld">
              SFN <B v={frame == null ? '[frame mod 256]' : frame % 256} /> · network beacon every{' '}
              <B v={ms('beacon.network_period_ms')} /> · cluster beacon every{' '}
              <B v={ms('beacon.cluster_period_ms')} /> · count to trigger{' '}
              <B v={keyValue(settings, 'beacon.count_to_trigger') ?? '—'} /> · relative quality{' '}
              <B v={`${keyValue(settings, 'beacon.rel_quality_db') ?? '—'} dB`} /> · minimum quality{' '}
              <B v={`${keyValue(settings, 'beacon.min_quality_db') ?? '—'} dB`} />
            </span>
          </L>
          <L kind="ie" t="Random Access Resource IE" clause="6.4.3.4">
            <span className="fld">
              every <B v={`${keyValue(settings, 'rach.every_frames') ?? '—'} frames`} /> ·{' '}
              <B v={`${f?.door ?? '—'} subslots`} /> · valid <B v="until changed" /> · CW min{' '}
              <B v={cw('rach.cw_min_sig', 8)} /> · CW max <B v={cw('rach.cw_max_sig', 256)} /> ·
              answer within <B v="4 subslots" />
            </span>
            <span className="hint">
              The door: where and how long a node may send without a slot of its own.
            </span>
          </L>
          <L kind="ie" t="RD Capability short IE" clause="6.4.3.15">
            <span className="fld">
              the highest MCS it receives, above the beacon's · its HARQ feedback delay
            </span>
          </L>
          <L kind="ie" t="Access Token IE" clause="6.4.3.19">
            <span className="fld">
              Beacon Nonce <B v="[32 bits, new per beacon]" />
            </span>
          </L>
          <L kind="ie" t="Route Info IE" clause="6.4.3.2">
            <span className="fld">
              sink <B v={hex32(longId)} /> · route cost <B v="0" />
            </span>
            <span className="hint">A router sends its own cost here; nodes take the lowest.</span>
          </L>
          <L kind="ie" t="Joining Information IE" clause="6.4.3.17 · only while joining is open">
            <span className="fld">the CoJP endpoint</span>
          </L>
          <L kind="" t="Padding IE" clause="6.4.3.8">
            <span className="fld">to the end of the transport block</span>
          </L>
        </div>
        <div className="stack" style={{ gap: 8 }}>
          <span style={{ fontWeight: 600 }}>
            Network beacon <span className="hint">· every {ms('beacon.network_period_ms')}</span>
          </span>
          <span className="hint">
            Same physical header, MAC Header Type and Beacon header. In place of the Cluster Beacon
            and Random Access IEs:
          </span>
          <L kind="ie" t="Network Beacon IE" clause="6.4.2.2">
            <span className="fld">
              network beacon every <B v={ms('beacon.network_period_ms')} /> · cluster beacon every{' '}
              <B v={ms('beacon.cluster_period_ms')} /> · next cluster channel · time to the next
              cluster beacon
            </span>
            <span className="hint">
              Lets a searching node find the cluster beacon without listening for a whole period.
            </span>
          </L>
          <span className="hint">
            Then RD Capability short, Access Token, Route Info, Joining Information and Padding.
          </span>
          <div className="note stack" style={{ gap: 4 }}>
            <b>What a node does with it</b>
            <span className="hint">
              It takes the MCS from the physical header, checks the Network ID, sets its clock by
              the beacon, notes the signal and the route cost, and asks to associate in the next
              door the Random Access IE names.
            </span>
          </div>
        </div>
      </div>
    </Card>
  );
}
