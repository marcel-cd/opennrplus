// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { ConflictException, ServiceUnavailableException } from '@nestjs/common';
import type { GatewayUpdate } from '@opennrplus/shared';
import { describe, expect, it, vi } from 'vitest';
import type { Db } from '../db/client.js';
import type { GatewayAuditService } from '../gateways/audit.service.js';
import type { GatewaysService } from '../gateways/gateways.service.js';
import type { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import type { GatewayImagesService } from './gateway-images.service.js';
import { GatewayUpdateService } from './gateway-update.service.js';

// These read the environment at import; the tests need none of them.
vi.mock('../db/db.module.js', () => ({ DB: Symbol('DB') }));
vi.mock('../ingress/mqtt-publisher.service.js', () => ({ MqttPublisherService: class {} }));
vi.mock('../gateways/gateways.service.js', () => ({ GatewaysService: class {} }));
vi.mock('../gateways/audit.service.js', () => ({ GatewayAuditService: class {} }));

/** The service with fakes: the gateway's row, an image, the broker. */
function setup(
  o: {
    lastSeenAt?: Date | null;
    update?: GatewayUpdate;
    connected?: boolean;
    hwModel?: number;
    chipId?: number;
  } = {},
) {
  const row = {
    id: 'g1',
    code: 'GW-07',
    lastSeenAt: o.lastSeenAt === undefined ? new Date() : o.lastSeenAt,
    update: o.update ?? null,
    hwModel: o.hwModel ?? 1,
    reportedHwModel: o.hwModel ?? 1,
  };
  const set = vi.fn((patch: { update: GatewayUpdate }) => ({
    where: () => ({ returning: async () => [{ ...row, update: patch.update }] }),
  }));
  const db = { update: () => ({ set }) } as unknown as Db;
  const audit = { record: vi.fn(async () => undefined) };
  let fail: Error | null = null;
  const publisher = {
    connected: o.connected ?? true,
    publishGatewayImage: vi.fn(async () => {
      if (fail) throw fail;
    }),
  };
  const svc = new GatewayUpdateService(
    db,
    { get: async () => row, announce: vi.fn() } as unknown as GatewaysService,
    {
      get: async () => ({
        id: 'i1',
        version: 'v0.4.0',
        chipId: o.chipId ?? 0,
        size: 4,
        data: Buffer.from('abcd'),
      }),
    } as unknown as GatewayImagesService,
    publisher as unknown as MqttPublisherService,
    audit as unknown as GatewayAuditService,
  );
  return { svc, set, audit, publisher, failWith: (e: Error) => (fail = e) };
}

const states = (set: ReturnType<typeof setup>['set']) =>
  set.mock.calls.map(([p]) => (p as { update: GatewayUpdate }).update.state);

describe('GatewayUpdateService.start', () => {
  it('records sent with the operator, then publishes the file', async () => {
    const t = setup();
    const out = await t.svc.start('g1', 'i1', 'user-1');
    expect(out.update?.state).toBe('sent');
    expect(t.publisher.publishGatewayImage).toHaveBeenCalledWith('GW-07', Buffer.from('abcd'));
    expect(t.audit.record).toHaveBeenCalledWith(
      expect.objectContaining({
        event: 'gateway_update',
        detail: expect.objectContaining({
          state: 'sent',
          version: 'v0.4.0',
          actorUserId: 'user-1',
        }),
      }),
    );
  });

  it('records not_sent when the broker does not take it', async () => {
    const t = setup();
    t.failWith(new Error('exceeding packets size'));
    await t.svc.start('g1', 'i1', 'user-1');
    await vi.waitFor(() => expect(states(t.set)).toEqual(['sent', 'not_sent']));
  });

  it('sends nothing to an offline gateway or one still at its update', async () => {
    const off = setup({ lastSeenAt: null });
    await expect(off.svc.start('g1', 'i1', 'u')).rejects.toBeInstanceOf(ConflictException);
    const busy = setup({
      update: {
        state: 'trial',
        version: 'v0.3.9',
        from: null,
        running: null,
        reason: null,
        at: new Date(),
      },
    });
    await expect(busy.svc.start('g1', 'i1', 'u')).rejects.toThrow(/still at its update/);
    for (const t of [off, busy]) {
      expect(t.publisher.publishGatewayImage).not.toHaveBeenCalled();
      expect(t.audit.record).not.toHaveBeenCalled();
    }
  });

  it('sends no image for another host chip than the gateway has', async () => {
    const t = setup({ hwModel: 2, chipId: 0 });
    await expect(t.svc.start('g1', 'i1', 'u')).rejects.toThrow(/for ESP32, .*runs on ESP32-S3/);
    expect(t.publisher.publishGatewayImage).not.toHaveBeenCalled();
    expect(t.audit.record).not.toHaveBeenCalled();
    const fits = setup({ hwModel: 2, chipId: 9 });
    await fits.svc.start('g1', 'i1', 'u');
    expect(fits.publisher.publishGatewayImage).toHaveBeenCalled();
  });

  it('503 while the cloud has no broker session, nothing recorded', async () => {
    const t = setup({ connected: false });
    await expect(t.svc.start('g1', 'i1', 'u')).rejects.toBeInstanceOf(ServiceUnavailableException);
    expect(t.audit.record).not.toHaveBeenCalled();
  });
});

describe('GatewayUpdateService.onProgress', () => {
  it('audits the JSON and makes a known state the gateway update', async () => {
    const t = setup();
    const ts = new Date('2026-12-16T10:00:00Z');
    await t.svc.onProgress('g1', ts, {
      state: 'rolled_back',
      version: 'v2',
      running: 'v1',
      reason: 'cloud',
    });
    expect(t.audit.record).toHaveBeenCalledWith({
      gatewayId: 'g1',
      event: 'gateway_update',
      detail: {
        ts: ts.toISOString(),
        state: 'rolled_back',
        version: 'v2',
        running: 'v1',
        reason: 'cloud',
      },
    });
    expect(states(t.set)).toEqual(['rolled_back']);
  });

  it('audits an unknown state but leaves the update as it was', async () => {
    const t = setup();
    await t.svc.onProgress('g1', new Date(), { state: 'dancing' });
    expect(t.audit.record).toHaveBeenCalledTimes(1);
    expect(t.set).not.toHaveBeenCalled();
  });
});
