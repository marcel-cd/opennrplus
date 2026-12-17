// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { AIRTIME_LISTEN_EVERY, AIRTIME_REPETITION } from '@opennrplus/shared';
import { Link } from '@tanstack/react-router';
import { FrameLegend, FrameStrip } from '../../components/network/FrameStrip.js';
import { Card, Empty, Hint } from '../../components/ui/Page.js';
import { useAirtimeProfiles, useNetworkSettings } from '../../hooks/api/network.js';
import { useNetworkModel } from '../../hooks/useNetworkModel.js';
import { framePlan, profileValue, reserved, running, slotShare, total } from '../../lib/airtime.js';
import { bool, num, obj, sec, str } from '../../lib/diag.js';
import { frames, pct } from '../../lib/format.js';

/** How the channel is shared (TS 103 636-4 4.3, 5.3, 6.4.3.3; fmap.c). */
export function AirtimeTab() {
  const settings = useNetworkSettings().data;
  const profiles = useAirtimeProfiles().data ?? [];
  const { on, nodes, gateways } = useNetworkModel();
  const fm = sec(gateways[0]?.radio, 'fmap');
  const plan = framePlan(settings, num(fm, 'beaconLen') ?? 4);
  if (!plan) {
    return (
      <Card>
        <Empty title="No gateway has reported its settings yet" />
      </Card>
    );
  }
  const res = reserved(plan);
  const slots = nodes
    .map((n) => ({ n, alloc: obj(sec(n.live, 'mac'), 'alloc') }))
    .filter((x) => bool(x.alloc, 'valid'));
  const slotRows = slots.map(({ n, alloc }) => ({
    label: `${n.name}'s slot`,
    detail: `${plan.pitch} subslots every ${frames(num(alloc, 'repeat') ?? 0)}`,
    share: slotShare(plan, num(alloc, 'repeat') ?? 0),
  }));
  const all = [...res, ...slotRows];
  const rep = (id: number, p: number) => profileValue(settings, id, AIRTIME_REPETITION) ?? p;
  const listen = (id: number, p: number) => profileValue(settings, id, AIRTIME_LISTEN_EVERY) ?? p;
  return (
    <>
      <Card
        title="One frame: 10 ms, 48 subslots"
        hint="DECT NR+ divides time into frames of 10 ms, 24 slots of two subslots of 208 µs each. Three kinds of frame, as the gateway lays them out."
      >
        <span style={{ fontWeight: 600 }}>
          A beacon frame <Hint>· every {plan.clusterMs / 1000} s</Hint>
        </span>
        <FrameStrip
          label="beacon frame"
          segs={[{ from: 0, len: plan.beaconLen, cls: 's-bcn', label: 'beacon' }]}
        />
        <span style={{ fontWeight: 600 }}>
          A random access frame{' '}
          <Hint>
            · every {plan.doorEvery}th, {plan.doorEvery * 10} ms
          </Hint>
        </span>
        <FrameStrip
          label="random access frame"
          segs={[
            { from: plan.doorStart, len: plan.doorLen, cls: 's-ra', label: 'random access' },
            { from: plan.respStart, len: plan.pitch, cls: 's-ans', label: 'answers' },
          ]}
        />
        <Hint>
          New nodes ask to join here, and nodes without a slot of their own send here. The gateway
          answers in the last block.
        </Hint>
        {slots.map(({ n, alloc }) => (
          <div key={n.device.id} className="stack" style={{ gap: 4 }}>
            <span style={{ fontWeight: 600 }}>
              {n.name}'s frame{' '}
              <Hint>
                · every {num(alloc, 'repeat')}th, {frames(num(alloc, 'repeat') ?? 0)}, from SFN{' '}
                {num(alloc, 'firstSfn')}
              </Hint>
            </span>
            <FrameStrip
              label={`${n.name}'s frame`}
              segs={[
                {
                  from: num(alloc, 'ulStart') ?? 0,
                  len: num(alloc, 'len') ?? plan.partLen,
                  cls: 's-ul',
                  label: 'node →',
                },
                {
                  from: num(alloc, 'dlStart') ?? 0,
                  len: num(alloc, 'len') ?? plan.partLen,
                  cls: 's-dl',
                  label: '← GW',
                },
              ]}
            />
          </div>
        ))}
        {!on && <Hint>Each node's own slot shows here while diagnostics are on.</Hint>}
        <FrameLegend />
      </Card>
      <div className="row">
        <Card flush title="Air reserved" hint="Share of the channel, whether it is used or not.">
          <div className="table-wrap">
            <table className="t">
              <tbody>
                {all.map((r) => (
                  <tr key={r.label}>
                    <td>{r.label}</td>
                    <td className="hint">{r.detail}</td>
                    <td className="num">{pct(r.share)}</td>
                  </tr>
                ))}
                <tr>
                  <td style={{ fontWeight: 600 }}>Together</td>
                  <td />
                  <td className="num" style={{ fontWeight: 600 }}>
                    {pct(total(all), 1)}
                  </td>
                </tr>
              </tbody>
            </table>
          </div>
          <div className="foot hint">
            Air used of it: not counted by the stack yet. A node without a slot of its own reserves
            nothing: it sends in the random access window.
          </div>
        </Card>
        <Card title="Room for nodes">
          <p>
            The gateway's child table holds <b>{running(settings)?.assoc?.maxChildren ?? 32}</b>{' '}
            nodes (<span className="mono">assoc.max_children</span>).
          </p>
          <Hint>
            Slots are not the limit: with {plan.partLen}-subslot parts a frame has room for several,
            and a slot every 2.5 s repeats only every 250 frames.
          </Hint>
        </Card>
      </div>
      <Card
        flush
        title="Airtime profiles"
        hint="The gateway's firmware picks one per node from what the node says when it joins. Change the numbers under Settings."
      >
        <div className="table-wrap">
          <table className="t">
            <thead>
              <tr>
                <th>Profile</th>
                <th>Own slot</th>
                <th>Listens</th>
                <th>Slot length</th>
                <th>Nodes</th>
              </tr>
            </thead>
            <tbody>
              {profiles.map((p) => {
                const r = rep(p.id, p.repetition);
                const l = listen(p.id, p.listenEvery);
                const users = nodes.filter((n) => str(n.child, 'profile') === p.name);
                return (
                  <tr key={p.name}>
                    <td style={{ fontWeight: 600 }}>
                      {p.label} <span className="hint mono">{p.name}</span>
                    </td>
                    <td>{r ? `every ${frames(r)}` : 'none, random access'}</td>
                    <td>
                      {p.alwaysListen
                        ? 'always'
                        : l === 1
                          ? 'every slot'
                          : `every ${l}th slot (${frames(r * l)})`}
                    </td>
                    <td>{p.length || plan.partLen} subslots</td>
                    <td className="wrap">
                      {on ? (
                        users.map((n, i) => (
                          <span key={n.device.id}>
                            {i > 0 && ', '}
                            <Link to="/nodes/$nodeId" params={{ nodeId: n.device.id }}>
                              {n.name}
                            </Link>
                          </span>
                        ))
                      ) : (
                        <Hint>live</Hint>
                      )}
                    </td>
                  </tr>
                );
              })}
            </tbody>
          </table>
        </div>
      </Card>
    </>
  );
}
