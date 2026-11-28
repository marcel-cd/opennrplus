// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { randomBytes } from 'node:crypto';
import { afterEach, beforeAll, beforeEach, describe, expect, it, vi } from 'vitest';
import type { GatewayAuditService } from '../gateways/audit.service.js';
import type { NodeMgmtStore, OpenCommand } from './jrc-mgmt.service.js';
import type { JrcPublisherService } from './jrc-publisher.service.js';
import { deriveCloudContext, EMPTY_REPLAY, type ReplayState } from './oscore-codec.js';
import { leafReceive, leafRespond, mirrorLeafContext } from './oscore-leaf.fixture.js';

// `JrcMgmtService` transitively imports `config/env.ts`, which exits the
// process on missing vars — set them, then load it in `beforeAll`.
let JrcMgmtService: typeof import('./jrc-mgmt.service.js').JrcMgmtService;

beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ JrcMgmtService } = await import('./jrc-mgmt.service.js'));
});

beforeEach(() => vi.useFakeTimers());
afterEach(() => vi.useRealTimers());

const SERIAL = 'DNR-LAB001';
const ACTOR = '11111111-2222-4333-8444-555555555555';
const UNPROVISION_HEX = `a201010268${Buffer.from('released').toString('hex')}`;

// The send path awaits the store a few times before it publishes.
const flush = async () => {
  for (let i = 0; i < 20; i++) await Promise.resolve();
};

function setup() {
  const psk = new Uint8Array(randomBytes(32));
  const eui64 = new Uint8Array(randomBytes(8));
  const euiHex = Buffer.from(eui64).toString('hex');
  const leaf = mirrorLeafContext(deriveCloudContext(psk, eui64));
  let ssn = 41;
  const store = {
    loadOpen: vi.fn(async (): Promise<OpenCommand[]> => []),
    insertPending: vi.fn(
      async (c: Parameters<NodeMgmtStore['insertPending']>[0]): Promise<OpenCommand> => ({
        id: 'cmd-1',
        serial: c.serial,
        eui64: c.eui64,
        type: c.type,
        reason: c.reason,
        attempts: 0,
        lastSentAt: null,
        failedRounds: 0,
      }),
    ),
    pskJrc: vi.fn(async () => psk),
    reserveSsn: vi.fn(async () => ssn++),
    markSent: vi.fn(async () => undefined),
    finish: vi.fn(async () => undefined),
  } satisfies NodeMgmtStore;
  const sent: Array<{ gatewayCode: string; message: Uint8Array }> = [];
  const publisher = {
    publish: (gatewayCode: string, _eui: Uint8Array, message: Uint8Array) =>
      sent.push({ gatewayCode, message }),
  };
  const audit = { record: vi.fn(async () => undefined) };
  const svc = new JrcMgmtService(
    store,
    publisher as unknown as JrcPublisherService,
    audit as unknown as GatewayAuditService,
  );

  // The node's side: decrypt each request against its own replay window.
  let replay: ReplayState = EMPTY_REPLAY;
  const leafGets = (i: number) => {
    const msg = sent[i]?.message;
    if (!msg) throw new Error(`no request #${i}`);
    const got = leafReceive(leaf, msg, replay);
    replay = got.newReplay;
    return got;
  };
  const request = () =>
    svc.requestUnprovision({
      serial: SERIAL,
      eui64,
      actorUserId: ACTOR,
      reason: 'released',
      shortAddr: 0x0004,
    });
  const events = () =>
    audit.record.mock.calls.map((c) => (c as unknown as [{ event: string }])[0].event);
  const rosterRepublished = vi.fn(async () => undefined);
  svc.setClosedListener(rosterRepublished);
  return { svc, store, sent, audit, leaf, euiHex, leafGets, request, events, rosterRepublished };
}

describe('JrcMgmtService — UNPROVISION', () => {
  it('sends to the gateway the node was last heard on and closes on 2.04', async () => {
    const t = setup();
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await t.request();
    await flush();

    expect(t.sent).toHaveLength(1);
    expect(t.sent[0]?.gatewayCode).toBe('GW-01');
    const got = t.leafGets(0);
    expect(Buffer.from(got.plaintext).toString('hex')).toBe(UNPROVISION_HEX);
    expect(Array.from(got.request.pivBytes)).toEqual([41]); // the reserved cloud SSN

    const ack = leafRespond(t.leaf, got.request, 0x44);
    expect(await t.svc.handleResponse('GW-01', t.euiHex, ack)).toBe(true);
    expect(t.store.finish).toHaveBeenCalledWith('cmd-1', 'acked', 0x44);
    expect(t.events()).toEqual(['node_unprovision_sent', 'node_unprovision_acked']);
    expect(t.store.insertPending).toHaveBeenCalledWith(
      expect.objectContaining({ shortAddr: 0x0004 }),
    );
    // Only now does the roster drop the node and its address.
    expect(t.rosterRepublished).toHaveBeenCalledTimes(1);
    // Answered — a duplicate ACK no longer matches anything.
    expect(await t.svc.handleResponse('GW-01', t.euiHex, ack)).toBe(false);
  });

  it('waits for the next sighting when no gateway is known', async () => {
    const t = setup();
    await t.request();
    await flush();
    expect(t.sent).toHaveLength(0);
    expect(t.rosterRepublished).not.toHaveBeenCalled();

    t.svc.onLeafSeen('GW-02', t.euiHex);
    await flush();
    expect(t.sent.map((s) => s.gatewayCode)).toEqual(['GW-02']);
  });

  it('answers the 4.01 Echo challenge once, with the Echo and a fresh PIV', async () => {
    const t = setup();
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await t.request();
    await flush();

    const first = t.leafGets(0);
    const echo = new Uint8Array(randomBytes(8));
    const challenge = leafRespond(t.leaf, first.request, 0x81, { echo, ownPiv: 0 });
    await t.svc.handleResponse('GW-01', t.euiHex, challenge);
    await flush();

    expect(t.sent).toHaveLength(2);
    const retry = t.leafGets(1);
    expect(Array.from(retry.request.pivBytes)).toEqual([42]);
    expect(retry.inner.options.find((o) => o.number === 252)?.value).toEqual(echo);

    await t.svc.handleResponse('GW-01', t.euiHex, leafRespond(t.leaf, retry.request, 0x44));
    expect(t.store.finish).toHaveBeenCalledWith('cmd-1', 'acked', 0x44);
  });

  it('tries three times on silence, then backs off until the node is seen again', async () => {
    const t = setup();
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await t.request();
    await flush();
    for (let i = 0; i < 3; i++) {
      await vi.advanceTimersByTimeAsync(JrcMgmtService.RESPONSE_TIMEOUT_MS);
      await flush();
    }
    expect(t.sent).toHaveLength(3);
    // Every try is a new request under its own PIV.
    expect(new Set([0, 1, 2].map((i) => t.leafGets(i).request.pivBytes[0])).size).toBe(3);

    // Seen right away: still inside the back-off (2 × timeout after one failed round).
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await flush();
    expect(t.sent).toHaveLength(3);

    await vi.advanceTimersByTimeAsync(JrcMgmtService.RESPONSE_TIMEOUT_MS);
    t.svc.onLeafSeen('GW-03', t.euiHex);
    await flush();
    expect(t.sent).toHaveLength(4);
    expect(t.sent[3]?.gatewayCode).toBe('GW-03');
    expect(t.store.finish).not.toHaveBeenCalled();
  });

  it('records 4.00 / 5.01 as rejected', async () => {
    const t = setup();
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await t.request();
    await flush();
    const got = t.leafGets(0);
    await t.svc.handleResponse('GW-01', t.euiHex, leafRespond(t.leaf, got.request, 0xa1));
    expect(t.store.finish).toHaveBeenCalledWith('cmd-1', 'rejected', 0xa1);
    expect(t.events()).toContain('node_unprovision_rejected');
  });

  it('keeps waiting when a response fails to authenticate', async () => {
    const t = setup();
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await t.request();
    await flush();
    const got = t.leafGets(0);
    const forged = leafRespond(t.leaf, got.request, 0x44);
    forged[forged.length - 1] = (forged[forged.length - 1] ?? 0) ^ 0xff;
    expect(await t.svc.handleResponse('GW-01', t.euiHex, forged)).toBe(true);
    expect(t.store.finish).not.toHaveBeenCalled();

    await t.svc.handleResponse('GW-01', t.euiHex, leafRespond(t.leaf, got.request, 0x44));
    expect(t.store.finish).toHaveBeenCalledWith('cmd-1', 'acked', 0x44);
  });

  it('closes the command when the node rejoins as a pledge', async () => {
    const t = setup();
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await t.request();
    await flush();
    t.svc.onJoinRequest(SERIAL);
    await flush();
    expect(t.store.finish).toHaveBeenCalledWith('cmd-1', 'acked', null);
    expect(t.rosterRepublished).toHaveBeenCalledTimes(1);

    await vi.advanceTimersByTimeAsync(JrcMgmtService.RESPONSE_TIMEOUT_MS * 3);
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await flush();
    expect(t.sent).toHaveLength(1);
  });

  it('resumes commands left pending across a restart', async () => {
    const t = setup();
    const eui64 = Uint8Array.from(Buffer.from(t.euiHex, 'hex'));
    t.store.loadOpen.mockResolvedValueOnce([
      {
        id: 'cmd-9',
        serial: SERIAL,
        eui64,
        type: 1,
        reason: 'released',
        attempts: 2,
        lastSentAt: null,
        failedRounds: 0,
      },
    ]);
    await t.svc.onModuleInit();
    t.svc.onLeafSeen('GW-01', t.euiHex);
    await flush();
    expect(t.sent).toHaveLength(1);
    // Not the first transmission: no second "sent" audit row.
    expect(t.events()).toEqual([]);
  });
});
