// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useNavigate } from '@tanstack/react-router';
import { useConfirm } from '../../components/ConfirmProvider.js';
import { GatewayBeacon } from '../../components/gateway/GatewayBeacon.js';
import { GatewayHost } from '../../components/gateway/GatewayHost.js';
import {
  GatewayChannel,
  GatewayCounters,
  GatewayRadio,
} from '../../components/gateway/GatewayRadio.js';
import { LiveMark, WhenLive } from '../../components/ui/Live.js';
import { Card, Empty, Fact, Facts, Hint, Kpi, Page } from '../../components/ui/Page.js';
import { useDiagnostics } from '../../hooks/api/diagnostics.js';
import { useDeleteGateway, useGateway, useGatewayAudit } from '../../hooks/api/gateways.js';
import { useOpenJoining } from '../../hooks/api/joining.js';
import { useAirtimePolicies, useNetwork, useNetworkSettings } from '../../hooks/api/network.js';
import { useRegisteredNodes } from '../../hooks/api/registered-nodes.js';
import { hostLive, num, radioLive, sec } from '../../lib/diag.js';
import { dur, fmtDate, fmtDateTime, frames, groupHex } from '../../lib/format.js';
import { gatewayOnline } from '../../lib/nodes.js';

/** One gateway: always what the cloud knows, live its radio and host (plan 6.3d). */
export function GatewayPage({ gatewayId }: { gatewayId: string }) {
  const { data: g, isLoading } = useGateway(gatewayId);
  const settings = useNetworkSettings().data;
  const net = useNetwork().data;
  const policies = (useAirtimePolicies().data ?? []).filter(
    (p) => g && p.gateways.includes(g.code),
  );
  const audit = useGatewayAudit(gatewayId).data ?? [];
  const diag = useDiagnostics().data;
  const reg = useRegisteredNodes().data ?? [];
  const open = useOpenJoining(gatewayId);
  const del = useDeleteGateway();
  const confirm = useConfirm();
  const nav = useNavigate();
  if (!g) {
    return (
      <Page title="Gateway" back={{ to: '/gateways', label: 'Gateways' }}>
        <Empty title={isLoading ? 'Loading…' : 'No such gateway'} />
      </Page>
    );
  }
  const radio = radioLive(diag, g.id);
  const mac = sec(radio, 'mac');
  const conf = settings?.gateways.find((x) => x.code === g.code);
  const online = gatewayOnline(g);
  const joined = reg.filter((r) => r.admittedBy === g.code && r.claimState === 'committed').length;
  const remove = async () => {
    if (
      await confirm({
        title: `Remove ${g.name ?? g.code}?`,
        message:
          'Its certificate is revoked and the broker cuts it off at once. If it is still in this network, it shows up under “Found in your network” again. Its nodes join another gateway of the network.',
        confirmLabel: 'Remove',
        danger: true,
      })
    )
      del.mutate(g.id, { onSuccess: () => void nav({ to: '/gateways' }) });
  };

  return (
    <Page
      title={g.name ?? g.code}
      back={{ to: '/gateways', label: 'Gateways' }}
      sub={
        <>
          <span className={`pill ${online ? 'ok' : 'err'}`}>{online ? 'Online' : 'Offline'}</span>{' '}
          <span className="mono">{g.code}</span> · built with{' '}
          <span className="mono">{conf?.confName ?? '—'}</span> · firmware{' '}
          <span className="mono">{g.firmware ?? '—'}</span>
        </>
      }
      actions={
        <>
          <LiveMark />
          <button
            type="button"
            className="btn"
            disabled={open.isPending}
            onClick={() => open.mutate({ seconds: 120 })}
          >
            Open joining here
          </button>
          <button type="button" className="btn danger" onClick={() => void remove()}>
            Remove
          </button>
        </>
      }
    >
      <section className="grid-kpi">
        <Kpi
          label="Nodes joined through it"
          value={mac ? (num(mac, 'children') ?? '—') : joined}
          unit={num(mac, 'childrenMax') ? `of ${num(mac, 'childrenMax')}` : undefined}
          hint={mac ? 'Its children now, live' : 'From the join reports'}
        />
        <Kpi
          label="Channel"
          value={num(mac, 'carrier') ?? '—'}
          hint={mac ? 'Chosen at its start' : 'Shows while diagnostics are on'}
        />
        <Kpi
          label="Up for"
          value={dur(g.uptimeSec)}
          hint={`Last status ${fmtDateTime(g.lastSeenAt)}`}
        />
        <Kpi
          label="Joining"
          value={(g.joiningLeftSec ?? 0) === 0 ? 'closed' : 'open'}
          hint={
            (g.joiningLeftSec ?? 0) > 0
              ? `${dur(g.joiningLeftSec)} left`
              : 'Its button BUT1 opens it'
          }
        />
      </section>

      <div className="row">
        <Card title="Certificate and cloud" hint="How this cloud knows it is this gateway.">
          <Facts>
            <Fact k="Key fingerprint">
              <span className="mono">{g.keyFingerprint ?? '—'}</span>
            </Fact>
            <Fact k="Address">
              {g.lanAddress ? (
                <>
                  <a
                    className="mono"
                    href={`http://${g.lanAddress}/`}
                    target="_blank"
                    rel="noreferrer"
                  >
                    {g.lanAddress}
                  </a>{' '}
                  <Hint>
                    · its setup page, open for 10 minutes after its button was held for 3 s
                  </Hint>
                </>
              ) : (
                <Hint>not in this cloud's network</Hint>
              )}
            </Fact>
            <Fact k="Added">{fmtDate(g.addedAt)}</Fact>
            <Fact k="Certificate from">{fmtDate(g.enrolledAt)}</Fact>
            <Fact k="Certificate valid until">{fmtDate(g.certExpiresAt)}</Fact>
            <Fact k="Certificate fingerprint">
              {g.certFingerprint ? (
                <span className="mono">{groupHex(g.certFingerprint.slice(0, 32))}…</span>
              ) : (
                '—'
              )}
            </Fact>
            <Fact k="Connection">
              MQTT over TLS <Hint>· its certificate, no password</Hint>
            </Fact>
          </Facts>
        </Card>
        <Card
          title="Settings it was built with"
          hint="The settings file the gateway reports at every connect (plan 4.10b)."
        >
          <Facts>
            <Fact k="Radio">
              <span className="mono">{conf?.confName ?? '—'}</span>
            </Fact>
            <Fact k="Host">
              <span className="mono">{conf?.hostConfName ?? '—'}</span>
            </Fact>
            <Fact k="Reported">{fmtDateTime(conf?.reportedAt)}</Fact>
            <Fact k="Speed">
              {settings?.fixed
                ? `MCS ${settings.fixed.mcs}, parts of ${settings.fixed.partLen} subslots`
                : '—'}
            </Fact>
            <Fact k="Network keys">{net ? `key index ${net.keyIndex}` : '—'}</Fact>
          </Facts>
        </Card>
      </div>

      <Card
        flush
        title="Airtime policies it runs"
        hint="Its firmware picks one per node from what the node says when it joins (Power Const, FT mode)."
      >
        <div className="table-wrap">
          <table className="t">
            <thead>
              <tr>
                <th>Policy</th>
                <th>Own slot every</th>
                <th>Listens</th>
                <th>Slot length</th>
              </tr>
            </thead>
            <tbody>
              {policies.map((p) => (
                <tr key={p.name}>
                  <td style={{ fontWeight: 600 }}>
                    {p.label} <span className="hint mono">{p.name}</span>
                  </td>
                  <td>{p.repetition ? frames(p.repetition) : 'none, random access'}</td>
                  <td>
                    {p.alwaysListen
                      ? 'always'
                      : p.listenEvery === 1
                        ? 'every slot'
                        : `every ${p.listenEvery}th slot`}
                  </td>
                  <td>{p.length || settings?.fixed?.partLen || '—'} subslots</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>

      <GatewayBeacon
        settings={settings}
        networkId={net?.networkId ?? null}
        longId={num(mac, 'longId')}
        shortId={num(mac, 'shortId')}
        frame={num(mac, 'frame')}
      />

      <WhenLive what="Its radio, frame, counters, host and the link between them">
        <div className="row">
          <GatewayRadio radio={radio} networkId={net?.networkId ?? null} />
          <GatewayChannel radio={radio} />
        </div>
        <GatewayCounters radio={radio} />
        <GatewayHost host={hostLive(diag, g.id)} />
      </WhenLive>

      <Card title="Events" hint="Its connects, joins opened, commands; newest first.">
        <ol className="events">
          {audit.slice(0, 12).map((a) => (
            <li key={a.id}>
              <time>{fmtDateTime(a.ts)}</time>
              <span>{a.event.replace(/_/g, ' ')}</span>
            </li>
          ))}
        </ol>
        {audit.length === 0 && <Hint>Nothing yet.</Hint>}
      </Card>
    </Page>
  );
}
