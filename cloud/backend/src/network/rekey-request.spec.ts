// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { ConflictException } from '@nestjs/common';
import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { NetworkConfigRow } from '../gateways/network.service.js';

// The controller imports the realtime gateway, which loads `config/env.ts`;
// that exits the process on missing vars — set them, then load it.
let NetworkOperatorController: typeof import('./network-operator.controller.js').NetworkOperatorController;
beforeAll(async () => {
  process.env.DATABASE_URL ??= 'postgres://test:test@localhost:5432/test';
  process.env.AUTH_SECRET ??= 'test-secret-test-secret-test-secret';
  ({ NetworkOperatorController } = await import('./network-operator.controller.js'));
});

const OWNER = '6a480a9b-986a-4213-b63d-c95fadb0957b';

function harness(owner: string | null, requests: number | null) {
  const row: NetworkConfigRow = {
    networkId: 0x5c3a91e7,
    version: 3,
    channel: null,
    mac: {},
    macVersion: 1,
    reportIntervalS: null,
    joinKeyFingerprint: null,
    keyIndex: 0,
    rekey: null,
    ownerGatewayId: owner,
    restoring: false,
    rekeyRequests: requests ?? 0,
    stateAt: null,
    nodes: 2,
    settingsVersion: null,
  };
  const network = { requestRekey: vi.fn(async () => requests), config: async () => row };
  const config = { publishFor: vi.fn(async () => true) };
  const audit = { record: vi.fn(async () => {}) };
  const c = new NetworkOperatorController(
    network as never,
    config as never,
    audit as never,
    { publishCacheInvalidate: () => {} } as never,
    {} as never,
    {} as never,
  );
  return { c, network, config, audit };
}

describe('"Change network keys" (K2): a request to the gateway that runs the network', () => {
  it('counts one more request, audits it, and sends the NetworkConfig to that gateway', async () => {
    const t = harness(OWNER, 5);
    const view = await t.c.requestRekey('the-operator');
    expect(t.network.requestRekey).toHaveBeenCalledOnce();
    expect(t.audit.record).toHaveBeenCalledWith({
      gatewayId: OWNER,
      event: 'network_rekey',
      detail: { phase: 'requested', requests: 5, actorUserId: 'the-operator' },
    });
    expect(t.config.publishFor).toHaveBeenCalledWith(OWNER);
    // No phase in the cloud: the gateway reports it when it began.
    expect(view.rekey).toBeNull();
    expect(view.rekeyRequests).toBe(5);
  });

  it('without a gateway that runs the network there is no one to ask', async () => {
    const t = harness(null, null);
    await expect(t.c.requestRekey('the-operator')).rejects.toBeInstanceOf(ConflictException);
    expect(t.audit.record).not.toHaveBeenCalled();
    expect(t.config.publishFor).not.toHaveBeenCalled();
  });
});
