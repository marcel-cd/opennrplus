// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Device } from '@opennrplus/shared';
import { useNavigate } from '@tanstack/react-router';
import { useState } from 'react';
import { useSetLed } from '../../hooks/api/device-data.js';
import { useDeleteDevice, useUpdateDevice } from '../../hooks/api/devices.js';
import { useConfirm, usePrompt } from '../ConfirmProvider.js';

/** LED, rename, remove (remove releases it and changes the network keys, K2). */
export function NodeActions({ device, name }: { device: Device; name: string }) {
  const led = useSetLed(device.id);
  const update = useUpdateDevice();
  const remove = useDeleteDevice();
  const confirm = useConfirm();
  const prompt = usePrompt();
  const nav = useNavigate();
  const [color, setColor] = useState('#1d4ed8');

  const setLed = (hex: string) => {
    const v = Number.parseInt(hex.slice(1), 16);
    led.mutate({ red: (v >> 16) & 255, green: (v >> 8) & 255, blue: v & 255 });
  };
  const rename = async () => {
    const next = await prompt({
      title: 'Rename the node',
      input: { label: 'Name', value: name },
      confirmLabel: 'Rename',
    });
    if (next != null && next.trim() !== name) {
      update.mutate({ id: device.id, input: { name: next.trim() || null } });
    }
  };
  const del = async () => {
    const ok = await confirm({
      title: `Remove ${name}?`,
      message:
        'It is released: it has to join and be approved again. The network keys change for every other node (rekey).',
      confirmLabel: 'Remove',
      danger: true,
    });
    if (ok) remove.mutate(device.id, { onSuccess: () => void nav({ to: '/nodes' }) });
  };

  return (
    <>
      <span style={{ display: 'inline-flex', gap: 6, alignItems: 'center' }}>
        <input
          type="color"
          aria-label="LED colour"
          value={color}
          onChange={(e) => setColor(e.target.value)}
          style={{ width: 40, height: 40, border: 0, background: 'none', padding: 0 }}
        />
        <button
          type="button"
          className="btn"
          disabled={led.isPending}
          onClick={() => setLed(color)}
        >
          Set the LED
        </button>
        <button type="button" className="btn" onClick={() => setLed('#000000')}>
          LED off
        </button>
      </span>
      <button type="button" className="btn" onClick={rename}>
        Rename
      </button>
      <button type="button" className="btn danger" onClick={() => void del()}>
        Remove
      </button>
    </>
  );
}
