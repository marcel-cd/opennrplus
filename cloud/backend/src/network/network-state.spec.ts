// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { parseTopic } from '@opennrplus/shared';
import { type DecodedNetworkState, decodeProtobufUplink } from '@opennrplus/shared/mqtt/encoding';
import { onrp } from '@opennrplus/shared/proto';
import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { NetworkRow } from '../db/schema/network.js';
import { openNetwork } from '../secrets/network-secrets.js';
import { SecretBox } from '../secrets/secret-box.js';
import { blockOf, networkChanged, stateProblem, stateToRow } from './network-state.rules.js';

// The service imports the realtime gateway, which loads `config/env.ts`;
// that exits the process on missing vars — set them, then load it.
let NetworkStateService: typeof import('./network-state.service.js').NetworkStateService;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ NetworkStateService } = await import('./network-state.service.js'));
});

const OWNER = '6a480a9b-986a-4213-b63d-c95fadb0957b';
const Phase = onrp.cloud.NetworkState.Phase;

/** What a gateway publishes on tb/<gw>/network/state, decoded as the ingress does. */
function received(s: onrp.cloud.INetworkState): DecodedNetworkState {
  const topic = parseTopic('tb/GW-01/network/state');
  if (!topic) throw new Error('topic not parsed');
  const bytes = onrp.cloud.UplinkEnvelope.encode({ networkState: s }).finish();
  const d = decodeProtobufUplink(topic, bytes);
  if (d.kind !== 'network/state') throw new Error(d.kind);
  return d.data;
}

const fresh: onrp.cloud.INetworkState = {
  networkId: 0x5c3a91e7,
  sinkLongRdId: 1,
  keyIndex: 0,
  macIntegrityKey: new Uint8Array(16).fill(0x11),
  macCipherKey: new Uint8Array(16).fill(0x22),
  otherIndex: 0xff,
  phase: Phase.NONE,
  joinKey: new Uint8Array(32).fill(0x33),
  longRdFirst: 0x0100,
  longRdLast: 0x01ff,
  settingsVersion: 2,
  rekeyRequests: 0,
  nodes: 5,
};

describe("a gateway's NetworkState", () => {
  it('comes on tb/<gw>/network/state; other_index 0xFF: no second pair', () => {
    const s = received(fresh);
    expect(s.networkId).toBe(0x5c3a91e7);
    expect(s.phase).toBe('none');
    expect(s.other).toBeNull();
    expect(stateProblem(s)).toBeNull();
    const row = stateToRow(s, new Date());
    expect(row).toMatchObject({
      otherKeyIndex: null,
      otherIntegrityKey: null,
      rekeyPhase: null,
      rekeyPhaseAt: null,
      sinkLongRdId: 1,
      longRdFirst: 0x0100,
      nodes: 5,
      settingsVersion: 2,
    });
  });

  it('a key change: its phase, its start phase_s ago, the second pair', () => {
    const now = new Date('2026-12-15T10:00:00Z');
    const s = received({
      ...fresh,
      phase: Phase.HANDING_OUT,
      phaseS: 90,
      reason: 'node removed',
      otherIndex: 1,
      otherIntegrityKey: new Uint8Array(16).fill(0x44),
      otherCipherKey: new Uint8Array(16).fill(0x55),
    });
    const row = stateToRow(s, now);
    expect(row.rekeyPhase).toBe('handing_out');
    expect(row.rekeyPhaseAt).toEqual(new Date('2026-12-15T09:58:30Z'));
    expect(row.rekeyReason).toBe('node removed');
    expect(row.otherKeyIndex).toBe(1);
    expect(stateToRow(received({ ...fresh, phase: Phase.GRACE }), now).rekeyPhase).toBe('grace');
  });

  it('drops a phase it does not know rather than show it wrong', () => {
    expect(() => received({ ...fresh, phase: 7 as onrp.cloud.NetworkState.Phase })).toThrow();
  });

  it('is not taken without a valid Network ID, keys, join key, sink', () => {
    expect(stateProblem(received({ ...fresh, networkId: 0x5c3a9100 }))).toMatch(/Network ID/);
    expect(stateProblem(received({ ...fresh, networkId: 0xe7 }))).toMatch(/Network ID/);
    expect(stateProblem(received({ ...fresh, macCipherKey: new Uint8Array(8) }))).toMatch(/MAC/);
    expect(stateProblem(received({ ...fresh, joinKey: new Uint8Array(0) }))).toMatch(/join key/);
    expect(stateProblem(received({ ...fresh, sinkLongRdId: 0 }))).toMatch(/sink/);
  });

  it('the block its range is, if it is one', () => {
    expect(blockOf(0x0100, 0x01ff)).toBe(1);
    expect(blockOf(0x0300, 0x03ff)).toBe(3);
    expect(blockOf(0x0180, 0x027f)).toBeNull();
    expect(blockOf(0, 0)).toBeNull();
  });
});

const box = new SecretBox(Buffer.alloc(32, 0x7e));
const ROW_ID = '7a1e59c6-a5ee-41f5-a950-cd6678471596';

/** The network row as the owner left it last, and a service around it. */
function harness(row: Partial<NetworkRow>) {
  const updates: Record<string, unknown>[] = [];
  const db = {
    update: () => ({
      set: (v: Record<string, unknown>) => ({ where: async () => updates.push(v) }),
    }),
    execute: async () => ({ rowCount: 1, rows: [] }),
  };
  const full = {
    id: ROW_ID,
    rekeyRequests: 0,
    ownerRestoring: false,
    keyIndex: 0,
    ...row,
  } as NetworkRow;
  const config = { publishFor: vi.fn(async () => true), publishFollowers: vi.fn(async () => 1) };
  const audit = { record: vi.fn(async () => {}) };
  const svc = new NetworkStateService(
    db as never,
    { ensureRow: async () => full } as never,
    config as never,
    audit as never,
    { publishCacheInvalidate: () => {} } as never,
    box,
  );
  Object.assign(svc, { log: { log() {}, warn() {} } });
  return { svc, updates, config, audit };
}

describe('the network row mirrors the gateway that runs the network', () => {
  it('takes it from the owner only', async () => {
    const t = harness({ ownerGatewayId: 'another' });
    expect(await t.svc.onState(OWNER, 'GW-01', received(fresh))).toBe(false);
    expect(t.updates).toEqual([]);
    expect(t.config.publishFollowers).not.toHaveBeenCalled();
  });

  it("the owner's network to the followers when it changed, the requests it took counted", async () => {
    const t = harness({ ownerGatewayId: OWNER, networkId: null, rekeyRequests: 2 });
    expect(await t.svc.onState(OWNER, 'GW-01', received({ ...fresh, rekeyRequests: 5 }))).toBe(
      true,
    );
    expect(t.updates[0]).toMatchObject({ networkId: 0x5c3a91e7, rekeyRequests: 5, nodes: 5 });
    expect(t.config.publishFollowers).toHaveBeenCalledWith(OWNER);
    // The keys go to the row encrypted, bound to it; they open as reported.
    const written = { id: ROW_ID, ...t.updates[0] } as NetworkRow;
    expect(written.secretsVersion).toBe(1);
    expect(Buffer.from(written.joinKey!).includes(Buffer.alloc(32, 0x33))).toBe(false);
    const opened = openNetwork(box, written);
    expect(Buffer.from(opened.macCipherKey!).toString('hex')).toBe('22'.repeat(16));
    expect(Buffer.from(opened.joinKey!).toString('hex')).toBe('33'.repeat(32));
    // The same network again (a reconnect): nothing new for the followers.
    const s = received(fresh);
    const same = harness({ ownerGatewayId: OWNER, ...stateToRow(s, new Date()) } as never);
    await same.svc.onState(OWNER, 'GW-01', s);
    expect(same.config.publishFollowers).not.toHaveBeenCalled();
    expect(same.updates[0]).toMatchObject({ rekeyRequests: 0 });
  });

  it("a phase change is audited; the operator's requests stay above what it took", async () => {
    const t = harness({ ownerGatewayId: OWNER, networkId: null, rekeyRequests: 3 });
    await t.svc.onState(OWNER, 'GW-01', received({ ...fresh, phase: Phase.GRACE, reason: 'x' }));
    expect(t.updates[0]).toMatchObject({ rekeyPhase: 'grace', rekeyRequests: 3 });
    expect(t.audit.record).toHaveBeenCalledWith(
      expect.objectContaining({ event: 'network_rekey', detail: expect.anything() }),
    );
  });

  it('a new board of the owner: its own fresh network is dropped until it restored', async () => {
    const restoring = { ownerGatewayId: OWNER, ownerRestoring: true, networkId: 0x0badcafe };
    const t = harness({ ...restoring, rekeyRequests: 4 });
    expect(await t.svc.onState(OWNER, 'GW-01', received(fresh))).toBe(false);
    expect(t.updates).toEqual([]);
    // It shows the network it was given: OWNER from now on, counting from its own requests.
    const done = await t.svc.onState(OWNER, 'GW-01', received({ ...fresh, networkId: 0x0badcafe }));
    expect(done).toBe(true);
    expect(t.updates[0]).toMatchObject({ ownerRestoring: false, rekeyRequests: 0 });
    expect(t.config.publishFor).toHaveBeenCalledWith(OWNER);
    expect(t.audit.record).toHaveBeenCalledWith(
      expect.objectContaining({ event: 'network_restored' }),
    );
  });

  it('networkChanged: the keys and the IDs, not what is reported beside', () => {
    const s = received(fresh);
    const row = { ...stateToRow(s, new Date()) } as NetworkRow;
    expect(networkChanged(row, stateToRow(received({ ...fresh, nodes: 9 }), new Date()))).toBe(
      false,
    );
    const rekeyed = received({ ...fresh, keyIndex: 1 });
    expect(networkChanged(row, stateToRow(rekeyed, new Date()))).toBe(true);
  });
});
