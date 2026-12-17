// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import { useConfirm } from '../../components/ConfirmProvider.js';
import { joinText } from '../../components/node/JoinLog.js';
import { Card, Fact, Facts, Hint, Kpi } from '../../components/ui/Page.js';
import { useJoinLog } from '../../hooks/api/join-log.js';
import { useNetwork, useNetworkSettings, useRekey } from '../../hooks/api/network.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { running } from '../../lib/airtime.js';
import { num, sec } from '../../lib/diag.js';
import { dur, fmtDate, fmtDateTime, groupHex, plural } from '../../lib/format.js';
import { JOIN_HOW } from '../../lib/nodes.js';

/** Who may join, how a frame is protected, which keys are in use. */
export function SecurityTab() {
  const net = useNetwork().data;
  const settings = useNetworkSettings().data;
  const { on, nodes, gateways } = useNetworkModel();
  const log = (useJoinLog().data ?? []).filter((e) =>
    ['refused', 'removed', 'pending', 'edhoc_failed'].includes(e.event),
  );
  const rekey = useRekey();
  const confirm = useConfirm();
  const names = new Map(nodes.filter((n) => n.eui64).map((n) => [n.eui64 as string, n.name]));
  const bad = (k: string) => nodes.reduce((a, n) => a + (num(sec(n.live, 'macStats'), k) ?? 0), 0);
  const holding = nodes.filter((n) => n.device.keyIndex === net?.keyIndex).length;
  const rk = running(settings)?.rekey;
  const owner = gateways.find((g) => g.gateway.id === net?.ownerGatewayId);
  const doRekey = async () => {
    if (
      await confirm({
        title: 'Change the network keys?',
        message:
          'The gateway that runs the network changes them: every node gets the next keys one by one; then all switch. A node that is off gets them when it is heard again.',
        confirmLabel: 'Change keys',
      })
    )
      rekey.mutate();
  };
  return (
    <>
      <section className="grid-kpi">
        <Kpi
          label="Encryption"
          value={`mode ${settings?.fixed?.security ?? '—'}`}
          hint="MAC security on every node's link"
        />
        <Kpi
          label="Network keys"
          value={`index ${net?.keyIndex ?? '—'}`}
          hint={`${holding} of ${nodes.length} nodes hold them`}
        />
        <Kpi
          label="Frames refused"
          value={on ? bad('secErr') + bad('replay') : '—'}
          hint={
            on
              ? `Wrong MIC ${bad('secErr')}, replayed ${bad('replay')} · live`
              : 'Shows while diagnostics are on'
          }
        />
        <Kpi
          label="Joins refused"
          value={log.filter((e) => e.event === 'refused').length}
          hint="In the join log"
        />
      </section>

      <Card
        title="How every frame is protected"
        hint="MAC security mode 1: two AES-128 keys the network shares, one to sign, one to encrypt."
        aside={<span className="ref">TS 103 636-4 5.9.1, 6.3.2, 6.4.3.1 · rule S1</span>}
      >
        <span style={{ fontWeight: 600 }}>A data frame, as it goes on air</span>
        <div
          className="bar"
          role="img"
          aria-label="Header type and unicast header plain; the rest with the MIC encrypted"
        >
          <span className="b-plain" style={{ flex: 1 }}>
            Header Type
            <br />1 octet
          </span>
          <span className="b-plain" style={{ flex: 2.4 }}>
            Unicast header
            <br />
            addresses, sequence no.
          </span>
          <span className="b-enc" style={{ flex: 7 }}>
            mux headers and data
            <br />
            encrypted, AES-CTR
          </span>
          <span className="b-mic" style={{ flex: 1.6 }}>
            MIC
            <br />5 octets
          </span>
        </div>
        <Hint>
          The headers stay readable, so a receiver knows who sent it. The MIC is an AES-CMAC over
          the whole frame with the integrity key: a wrong one and the frame is dropped. Then
          everything after the header, the MIC too, is encrypted with the cipher key.
        </Hint>
        <span style={{ fontWeight: 600 }}>The counter block (IV): never the same twice</span>
        <div className="bar" role="img" aria-label="IV fields">
          <span className="b-plain" style={{ flex: 32 }}>
            Transmitter Long RD ID · 32
          </span>
          <span className="b-plain" style={{ flex: 32 }}>
            Receiver Long RD ID · 32
          </span>
          <span className="b-plain" style={{ flex: 32 }}>
            HPC · 32
          </span>
          <span className="b-plain" style={{ flex: 12 }}>
            Seq · 12
          </span>
          <span className="b-plain" style={{ flex: 20 }}>
            Block · 20
          </span>
        </div>
        <Hint>
          The hyper packet counter (HPC) counts up each time the 12-bit sequence number wraps. A
          receiver refuses a counter it has seen: a recorded frame sent again does nothing.
        </Hint>
        <span className="note hint">
          Beacons are not encrypted: they carry only what every radio needs to find the network.
          Joining starts on a plain link for the join messages only; those are protected end to end
          by the join itself.
        </span>
      </Card>

      <div className="row">
        <Card title="Network keys">
          <Facts>
            <Fact k="In use">
              key index <b>{net?.keyIndex ?? '—'}</b>{' '}
              <Hint>· an integrity and a cipher key, AES-128</Hint>
            </Fact>
            <Fact k="Held by">{`${holding} of ${plural(nodes.length, 'node')} · ${plural(gateways.length, 'gateway')}`}</Fact>
            <Fact k="Made by">
              {owner ? (owner.gateway.name ?? owner.gateway.code) : 'no gateway yet'}
              {net?.stateAt ? <Hint> · reported {fmtDateTime(net.stateAt)}</Hint> : null}
            </Fact>
            <Fact k="Changing now">
              {net?.rekey
                ? `${net.rekey.phase === 'handing_out' ? 'handing the next keys out' : 'old keys still accepted'} since ${fmtDateTime(net.rekey.since)}, until ${fmtDateTime(net.rekey.endsAt)} at the latest (${net.rekey.reason})`
                : 'no'}
            </Fact>
          </Facts>
          <Hint>
            The gateway that runs the network makes the keys and changes them; this cloud keeps a
            copy and never shows them. Other gateways get them over TLS, nodes inside their join
            session. A change goes to every node one by one, then all switch: handed out{' '}
            {dur(rk?.switchS)} ahead, the old ones still opened {dur(rk?.graceS)} after, a silent
            node asked again every {dur(rk?.retryS)}. Removing a node changes them by itself (K2).
          </Hint>
          <button
            type="button"
            className="btn"
            style={{ alignSelf: 'flex-start' }}
            disabled={rekey.isPending || !!net?.rekey || !net?.ownerGatewayId}
            onClick={() => void doRekey()}
          >
            Change the network keys now
          </button>
        </Card>
        <Card title="How a node gets the keys">
          <ol
            style={{ margin: 0, paddingLeft: 20, display: 'flex', flexDirection: 'column', gap: 6 }}
          >
            <li>
              At its first start a node makes its own key pair (P-256). Its fingerprint identifies
              it.
            </li>
            <li>
              It proves it holds that key to the gateway's join server: <b>EDHOC</b> (RFC 9528),
              over the plain join link.
            </li>
            <li>
              In the session that gives (<b>OSCORE</b>, RFC 8613) the join server sends it the
              network keys, the Network ID, its Long RD ID and the settings (<b>CoJP</b>, RFC 9031).
            </li>
          </ol>
          <Hint>
            Three ways in: at the gateway (button), approved here, registered beforehand. The one
            risk left is someone with a radio in range at the very moment a new node joins for the
            first time (trust on first use, K1); registering the key, or comparing the fingerprint,
            closes it.
          </Hint>
          <Link to="/nodes/add">Add nodes</Link>
        </Card>
      </div>

      <Card flush title="Per node">
        <div className="table-wrap">
          <table className="t">
            <thead>
              <tr>
                <th>Node</th>
                <th>Got in</th>
                <th>Key fingerprint</th>
                <th>Key index</th>
                {on && <th>Link counter</th>}
                {on && <th className="num">Wrong MIC</th>}
                {on && <th className="num">Replays</th>}
              </tr>
            </thead>
            <tbody>
              {nodes.map((n) => {
                const st = sec(n.live, 'macStats');
                return (
                  <tr key={n.device.id}>
                    <td>
                      <Link
                        to="/nodes/$nodeId"
                        params={{ nodeId: n.device.id }}
                        style={{ fontWeight: 600 }}
                      >
                        {n.name}
                      </Link>
                    </td>
                    <td>
                      {n.reg?.admittedHow
                        ? `${JOIN_HOW[n.reg.admittedHow]}, ${fmtDateTime(n.reg.admittedAt)}`
                        : '—'}
                    </td>
                    <td className="mono">
                      {n.reg?.keyFingerprint ? groupHex(n.reg.keyFingerprint) : '—'}
                    </td>
                    <td>{n.device.keyIndex ?? '—'}</td>
                    {on && <td>{sec(n.live, 'mac')?.linkHpc ? 'in step' : '—'}</td>}
                    {on && <td className="num">{num(st, 'secErr') ?? '—'}</td>}
                    {on && <td className="num">{num(st, 'replay') ?? '—'}</td>}
                  </tr>
                );
              })}
            </tbody>
          </table>
        </div>
        <div className="foot hint">
          A product build locks the debug port (APPROTECT) and boots only signed firmware;
          development builds do not (doc/security.org).
        </div>
      </Card>

      <div className="row">
        <Card title="Gateways">
          {gateways.map((g) => (
            <Facts key={g.gateway.id}>
              <Fact
                k={g.gateway.name ?? g.gateway.code}
              >{`certificate from this cloud since ${fmtDate(g.gateway.enrolledAt)}, valid until ${fmtDate(g.gateway.certExpiresAt)}`}</Fact>
            </Facts>
          ))}
          <Hint>
            To the cloud: MQTT over TLS with its own certificate. Its stored keys: flash, encrypted
            in release builds only.
          </Hint>
        </Card>
        <Card title="Security events" hint="From the join log, newest first.">
          <ol className="events">
            {log.slice(0, 8).map((e) => (
              <li key={`${e.gatewayCode}-${e.seq}`}>
                <time>{fmtDateTime(e.at ?? e.receivedAt)}</time>
                <span style={e.event === 'refused' ? { color: 'var(--err)' } : undefined}>
                  {joinText(e, names)}
                </span>
              </li>
            ))}
          </ol>
          {log.length === 0 && <Hint>Nothing yet.</Hint>}
        </Card>
      </div>
    </>
  );
}
