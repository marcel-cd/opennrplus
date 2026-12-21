// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { GatewayUpdate } from '@opennrplus/shared';
import { describe, expect, it } from 'vitest';
import {
  cloudUpdate,
  type UpdateTarget,
  updateFromProgress,
  updateRefusal,
  withTrialRadio,
} from './gateway-update.rules.js';

const now = new Date('2026-12-16T12:00:00Z');
const ago = (ms: number) => new Date(now.getTime() - ms);
const MIN = 60_000;

function gw(o: Partial<UpdateTarget> = {}): UpdateTarget {
  return {
    code: 'GW-01',
    lastSeenAt: ago(20_000),
    update: null,
    hwModel: 1,
    reportedHwModel: 1,
    ...o,
  };
}
function last(state: GatewayUpdate['state'], agoMs: number): GatewayUpdate {
  return { state, version: 'v1.2.0', from: null, running: null, reason: null, at: ago(agoMs) };
}

describe('updateRefusal: when an image may go to a gateway', () => {
  it('lets an online gateway without an update have one', () => {
    expect(updateRefusal(gw(), 'ESP32', now)).toBeNull();
  });

  it('sends a gateway only an image for its own host chip', () => {
    expect(updateRefusal(gw(), 'ESP32-S3', now)).toMatch(/for ESP32-S3.*runs on ESP32/);
    const reva = gw({ hwModel: 2, reportedHwModel: 2 });
    expect(updateRefusal(reva, 'ESP32-S3', now)).toBeNull();
    expect(updateRefusal(reva, 'ESP32', now)).toMatch(/for ESP32, .*runs on ESP32-S3/);
  });

  it('goes by the model the gateway reports, else by its hello', () => {
    expect(updateRefusal(gw({ hwModel: 1, reportedHwModel: 2 }), 'ESP32-S3', now)).toBeNull();
    expect(updateRefusal(gw({ hwModel: 2, reportedHwModel: 0 }), 'ESP32-S3', now)).toBeNull();
    expect(updateRefusal(gw({ hwModel: 2, reportedHwModel: null }), 'ESP32-S3', now)).toBeNull();
  });

  it('sends none to a gateway whose model is not known', () => {
    expect(updateRefusal(gw({ hwModel: null, reportedHwModel: null }), 'ESP32', now)).toMatch(
      /no gateway model known/,
    );
    expect(updateRefusal(gw({ hwModel: 64, reportedHwModel: 64 }), 'ESP32', now)).toMatch(
      /no gateway model known/,
    );
  });

  it('refuses a gateway that is offline or never seen', () => {
    expect(updateRefusal(gw({ lastSeenAt: ago(131_000) }), 'ESP32', now)).toMatch(/offline/);
    expect(updateRefusal(gw({ lastSeenAt: null }), 'ESP32', now)).toMatch(/offline/);
  });

  it('refuses while the last update is under way, within 15 min', () => {
    for (const s of ['sent', 'receiving', 'stored', 'trial'] as const) {
      expect(updateRefusal(gw({ update: last(s, 14 * MIN) }), 'ESP32', now)).toMatch(/still at/);
    }
  });

  it('takes the date as the database gives it back (a string)', () => {
    const u = { ...last('receiving', MIN), at: ago(MIN).toISOString() as unknown as Date };
    expect(updateRefusal(gw({ update: u }), 'ESP32', now)).toMatch(/v1\.2\.0/);
  });

  it('lets an update go once the last one ended or went silent for 15 min', () => {
    for (const s of ['good', 'refused', 'rolled_back', 'not_sent'] as const) {
      expect(updateRefusal(gw({ update: last(s, MIN) }), 'ESP32', now)).toBeNull();
    }
    expect(updateRefusal(gw({ update: last('receiving', 15 * MIN) }), 'ESP32', now)).toBeNull();
    expect(updateRefusal(gw({ update: last('trial', 20 * MIN) }), 'ESP32', now)).toBeNull();
  });
});

describe('updateFromProgress: the gateway event as its last update', () => {
  const at = now;

  it('maps each state with its fields', () => {
    expect(
      updateFromProgress({ state: 'receiving', version: 'v2', length: 1_200_000 }, at),
    ).toEqual({
      state: 'receiving',
      version: 'v2',
      from: null,
      running: null,
      reason: null,
      radio: null,
      at,
    });
    expect(updateFromProgress({ state: 'trial', version: 'v2', from: 'v1' }, at)).toMatchObject({
      state: 'trial',
      from: 'v1',
    });
    expect(
      updateFromProgress(
        { state: 'rolled_back', version: 'v2', running: 'v1', reason: 'radio' },
        at,
      ),
    ).toMatchObject({ state: 'rolled_back', version: 'v2', running: 'v1', reason: 'radio' });
    expect(
      updateFromProgress({ state: 'refused', version: 'v2', reason: 'busy' }, at),
    ).toMatchObject({ state: 'refused', reason: 'busy' });
    expect(updateFromProgress({ state: 'stored', version: 'v2' }, at)?.state).toBe('stored');
    expect(updateFromProgress({ state: 'good', version: 'v2' }, at)?.state).toBe('good');
  });

  it('drops what is no gateway state, and fields of the wrong kind', () => {
    expect(updateFromProgress({ state: 'exploded' }, at)).toBeNull();
    expect(updateFromProgress({ state: 'sent', version: 'v2' }, at)).toBeNull();
    expect(updateFromProgress({}, at)).toBeNull();
    expect(updateFromProgress({ state: 'good', version: 7 }, at)?.version).toBeNull();
  });

  it('the cloud word: sent, or not sent with the reason', () => {
    expect(cloudUpdate('sent', 'v2', at)).toEqual({
      state: 'sent',
      version: 'v2',
      from: null,
      running: null,
      reason: null,
      radio: null,
      at,
    });
    expect(cloudUpdate('not_sent', 'v2', at, 'broker down').reason).toBe('broker down');
  });

  it('a rollback keeps what the trial of the same version said of the radio', () => {
    const trial = updateFromProgress(
      { state: 'trial', version: 'v2', from: 'v1', radio: 'after the upload: no image listed' },
      at,
    );
    expect(trial?.radio).toBe('after the upload: no image listed');
    const back = updateFromProgress(
      { state: 'rolled_back', version: 'v2', running: 'v1', reason: 'radio' },
      at,
    )!;
    expect(withTrialRadio(back, trial)?.radio).toBe('after the upload: no image listed');
    expect(withTrialRadio(back, { ...trial!, version: 'v3' }).radio).toBeNull();
    expect(withTrialRadio(back, null).radio).toBeNull();
    const good = updateFromProgress({ state: 'good', version: 'v2' }, at)!;
    expect(withTrialRadio(good, trial).radio).toBeNull();
  });
});
