// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { useEffect, useId, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { useConfirm } from '../../components/ConfirmProvider.js';
import { SavedFooter } from '../../components/forms/SavedFooter.js';
import { IconTrash } from '../../components/shell/Icons.js';
import { useDeleteGateway, useUpdateGateway } from '../../hooks/api/gateways.js';
import { GATEWAY_COLORS as COLOR_SWATCHES } from '../../lib/entity-colors.js';

export function GatewaySettingsTab({
  gateway,
  onDeleted,
}: {
  gateway: Gateway;
  onDeleted?: () => void;
}) {
  const { t } = useTranslation();
  const colorGroupName = useId();
  const update = useUpdateGateway();
  const del = useDeleteGateway();
  const confirm = useConfirm();

  const [name, setName] = useState(gateway.name ?? '');
  const [description, setDescription] = useState(gateway.description ?? '');
  const [color, setColor] = useState(gateway.color);
  const [saving, setSaving] = useState(false);

  // biome-ignore lint/correctness/useExhaustiveDependencies: gateway.id anchors reset
  useEffect(() => {
    setName(gateway.name ?? '');
    setDescription(gateway.description ?? '');
    setColor(gateway.color);
  }, [gateway.id]);

  const dirty =
    name !== (gateway.name ?? '') ||
    description !== (gateway.description ?? '') ||
    color !== gateway.color;
  const footerState = saving ? 'saving' : dirty ? 'dirty' : 'clean';

  const save = async () => {
    setSaving(true);
    try {
      await update.mutateAsync({
        id: gateway.id,
        input: {
          name: name.trim() || null,
          description: description.trim() || null,
          color,
        },
      });
    } finally {
      setSaving(false);
    }
  };

  const revert = () => {
    setName(gateway.name ?? '');
    setDescription(gateway.description ?? '');
    setColor(gateway.color);
  };

  const onRelease = async () => {
    const ok = await confirm({
      title: t('gateways.settings.release'),
      message: t('gateways.settings.confirmRelease', { code: gateway.code }),
      confirmLabel: t('gateways.settings.release'),
      danger: true,
    });
    if (!ok) return;
    await del.mutateAsync(gateway.id);
    onDeleted?.();
  };

  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 16 }}>
      <section className="card" style={{ padding: 20 }}>
        <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
          <span className="card-title">{t('gateways.settings.basics')}</span>
        </div>
        <div style={{ display: 'grid', gap: 12, maxWidth: 560 }}>
          <label className="field">
            <span className="label">{t('gateways.settings.name')}</span>
            <input className="input" value={name} onChange={(e) => setName(e.target.value)} />
          </label>
          <label className="field">
            <span className="label">{t('gateways.settings.description')}</span>
            <textarea
              className="input"
              rows={3}
              value={description}
              onChange={(e) => setDescription(e.target.value)}
              placeholder={t('gateways.settings.descriptionPlaceholder') ?? ''}
            />
          </label>
          <div className="field">
            <span className="label">{t('gateways.settings.color')}</span>
            <div
              role="radiogroup"
              aria-label={t('gateways.settings.color')}
              style={{ display: 'flex', gap: 6, flexWrap: 'wrap' }}
            >
              {COLOR_SWATCHES.map((c) => (
                <input
                  key={c}
                  type="radio"
                  name={colorGroupName}
                  checked={color === c}
                  onChange={() => setColor(c)}
                  aria-label={c}
                  style={{
                    // Native radio without its UA chrome: the box is the swatch.
                    appearance: 'none',
                    margin: 0,
                    width: 24,
                    height: 24,
                    borderRadius: 4,
                    background: c,
                    border: color === c ? '2px solid var(--ink-0)' : '1px solid var(--line)',
                    cursor: 'pointer',
                  }}
                />
              ))}
            </div>
          </div>
        </div>
      </section>

      <section className="card" style={{ padding: 20, borderColor: 'var(--err)' }}>
        <div className="card-header" style={{ padding: 0, border: 'none', marginBottom: 12 }}>
          <span className="card-title" style={{ color: 'var(--err)' }}>
            {t('gateways.settings.dangerZone')}
          </span>
        </div>
        <p style={{ fontSize: 12, color: 'var(--ink-2)', margin: '0 0 10px 0' }}>
          {t('gateways.settings.releaseHint')}
        </p>
        <button type="button" className="btn ghost sm" onClick={onRelease}>
          <IconTrash /> {t('gateways.settings.release')}
        </button>
      </section>

      <SavedFooter
        state={footerState}
        onPrimary={save}
        onSecondary={revert}
        summary={dirty ? t('gateways.settings.dirtySummary') : undefined}
      />
    </div>
  );
}
