// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { GATEWAY_ONLINE_THRESHOLD_MS, type Gateway } from '@opennrplus/shared';
import { Link, Outlet, useNavigate, useParams } from '@tanstack/react-router';
import type { FormEvent } from 'react';
import { type CSSProperties, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { QuickCreateSheet } from '../components/forms/QuickCreateSheet.js';
import { IconPlus } from '../components/shell/Icons.js';
import { useDevices } from '../hooks/api/devices.js';
import { useClaimGateway, useGateways, useReorderGateways } from '../hooks/api/gateways.js';
import { ApiError } from '../lib/api.js';
import { formatAgo } from '../lib/time-zone.js';

function isOnline(g: Gateway): boolean {
  if (!g.lastSeenAt) return false;
  return Date.now() - new Date(g.lastSeenAt).getTime() < GATEWAY_ONLINE_THRESHOLD_MS;
}

/**
 * Split a pasted "serial + token" string into its two fields. Accepts
 * `<scheme>://<serial>/<token>` (a sticker QR URI, any scheme),
 * `<serial>:<token>` and `<serial> <token>`; null otherwise.
 */
function parseQrPaste(raw: string): { serial: string; token: string } | null {
  const trimmed = raw.trim();
  if (!trimmed) return null;
  const uri = trimmed.match(/^[a-z][a-z0-9+.-]*:\/\/([^/]+)\/(.+)$/i);
  if (uri) return { serial: uri[1]!.toUpperCase(), token: uri[2]!.trim().toUpperCase() };
  const split = trimmed.split(/[:\s]+/, 2);
  if (split.length === 2 && split[0]! && split[1]!) {
    return { serial: split[0]!.toUpperCase(), token: split[1]!.trim().toUpperCase() };
  }
  return null;
}

export function GatewaysLayout() {
  const { t } = useTranslation();
  const gateways = useGateways();
  const devices = useDevices();
  const claim = useClaimGateway();
  const reorder = useReorderGateways();

  const params = useParams({ strict: false });
  const gatewayId = (params as { gatewayId?: string }).gatewayId;
  const navigate = useNavigate();

  const [open, setOpen] = useState(false);
  const [serial, setSerial] = useState('');
  const [claimToken, setClaimToken] = useState('');
  const [name, setName] = useState('');
  const [claimError, setClaimError] = useState<string | null>(null);

  // A pasted "serial + token" in either field fills both.
  const onSerialChange = (raw: string) => {
    const parsed = parseQrPaste(raw);
    if (parsed) {
      setSerial(parsed.serial);
      setClaimToken(parsed.token);
    } else {
      setSerial(raw.toUpperCase());
    }
  };
  const onTokenChange = (raw: string) => {
    const parsed = parseQrPaste(raw);
    if (parsed) {
      setSerial(parsed.serial);
      setClaimToken(parsed.token);
    } else {
      setClaimToken(raw.toUpperCase());
    }
  };

  const resetForm = () => {
    setSerial('');
    setClaimToken('');
    setName('');
    setClaimError(null);
  };

  const onClaim = async (e: FormEvent<HTMLFormElement>) => {
    e.preventDefault();
    setClaimError(null);
    try {
      const created = await claim.mutateAsync({
        serial: serial.trim(),
        claimToken: claimToken.trim(),
        ...(name.trim() ? { name: name.trim() } : {}),
      });
      setOpen(false);
      resetForm();
      await navigate({ to: '/gateways/$gatewayId', params: { gatewayId: created.id } });
    } catch (err) {
      // The server's message is English; the status picks the translation.
      if (err instanceof ApiError) {
        const key =
          err.status === 404
            ? 'gateways.claim.errorUnregistered'
            : err.status === 403
              ? err.message.includes('disabled')
                ? 'gateways.claim.errorDisabled'
                : 'gateways.claim.errorInvalidToken'
              : err.status === 409 && err.message.includes('already claimed')
                ? 'gateways.claim.errorAlreadyYours'
                : 'gateways.claim.errorGeneric';
        setClaimError(t(key));
      } else {
        setClaimError(t('gateways.claim.errorGeneric'));
      }
    }
  };

  // Drag-and-drop reorder of the side list.
  const [dragIndex, setDragIndex] = useState<number | null>(null);
  const [overIndex, setOverIndex] = useState<number | null>(null);
  const [dropPos, setDropPos] = useState<'above' | 'below'>('above');
  const commitReorder = (from: number, to: number) => {
    const list = gateways.data ?? [];
    if (from === to || from < 0 || to < 0 || from >= list.length || to > list.length) return;
    const ids = list.map((g) => g.id);
    const [moved] = ids.splice(from, 1);
    if (!moved) return;
    const insertAt = from < to ? to - 1 : to;
    ids.splice(insertAt, 0, moved);
    reorder.mutate({ ids: ids as never });
  };

  const list = gateways.data ?? [];
  const totalDevices = devices.data?.length ?? 0;

  return (
    <div
      className="content"
      style={{ padding: 0, maxWidth: 'none', display: 'grid', gridTemplateColumns: '260px 1fr' }}
    >
      {/* Left rail — gateways list */}
      <aside className="projects-sidebar">
        <div className="projects-sidebar-head">
          <div className="row between" style={{ alignItems: 'center' }}>
            <h1 className="projects-sidebar-title">{t('gateways.title')}</h1>
            <button type="button" className="btn primary sm" onClick={() => setOpen(true)}>
              <IconPlus /> {t('gateways.newShort')}
            </button>
          </div>
          <div className="mono-tiny" style={{ marginTop: 6, color: 'var(--ink-3)' }}>
            {t('gateways.summary', { gateways: list.length, devices: totalDevices })}
          </div>
        </div>

        <nav className="projects-sidebar-list">
          {list.map((g, index) => {
            const selected = g.id === gatewayId;
            const online = isOnline(g);
            const ago = g.lastSeenAt ? formatAgo(g.lastSeenAt) : null;
            const isDragging = dragIndex === index;
            const isOver = overIndex === index && dragIndex !== index && dragIndex != null;
            const dotClass = online ? 'ok' : g.lastSeenAt ? 'err' : 'idle';
            const itemStyle: CSSProperties = {
              opacity: isDragging ? 0.4 : 1,
              boxShadow: isOver
                ? dropPos === 'above'
                  ? 'inset 0 2px 0 0 var(--accent)'
                  : 'inset 0 -2px 0 0 var(--accent)'
                : undefined,
              ...(selected ? { borderLeftColor: g.color, borderLeftWidth: 3 } : {}),
            };
            return (
              <Link
                key={g.id}
                to="/gateways/$gatewayId"
                params={{ gatewayId: g.id }}
                className={`projects-sidebar-item${selected ? ' active' : ''}`}
                draggable
                onDragStart={(e) => {
                  setDragIndex(index);
                  e.dataTransfer.effectAllowed = 'move';
                  e.dataTransfer.setData('text/plain', g.id);
                }}
                onDragEnd={() => {
                  setDragIndex(null);
                  setOverIndex(null);
                }}
                onDragOver={(e) => {
                  if (dragIndex == null || dragIndex === index) return;
                  e.preventDefault();
                  e.dataTransfer.dropEffect = 'move';
                  setOverIndex(index);
                  setDropPos(dragIndex > index ? 'above' : 'below');
                }}
                onDrop={(e) => {
                  e.preventDefault();
                  if (dragIndex == null) return;
                  const target = dragIndex > index ? index : index + 1;
                  commitReorder(dragIndex, target);
                  setDragIndex(null);
                  setOverIndex(null);
                }}
                style={itemStyle}
              >
                <span className="projects-sidebar-swatch" style={{ background: g.color }} />
                <div style={{ flex: 1, minWidth: 0 }}>
                  <div className="projects-sidebar-name">{g.name ?? g.code}</div>
                  <div
                    className="mono-tiny"
                    style={{
                      marginTop: 4,
                      color: 'var(--ink-3)',
                      display: 'flex',
                      gap: 6,
                      alignItems: 'center',
                    }}
                  >
                    <span className={`dot ${dotClass}`} />
                    <span>{g.code}</span>
                    {ago ? <span>· {ago}</span> : <span>· {t('gateways.neverSeen')}</span>}
                    {g.status === 'claimed' && (
                      <span
                        style={{
                          marginLeft: 'auto',
                          padding: '1px 6px',
                          borderRadius: 3,
                          background: 'color-mix(in oklch, var(--warn) 18%, var(--paper))',
                          color: 'color-mix(in oklch, var(--warn) 70%, black)',
                          fontSize: 9,
                          letterSpacing: '0.04em',
                          textTransform: 'uppercase',
                        }}
                      >
                        {t('gateways.statusChip.claimed')}
                      </span>
                    )}
                    {g.status === 'revoked' && (
                      <span
                        style={{
                          marginLeft: 'auto',
                          padding: '1px 6px',
                          borderRadius: 3,
                          background: 'color-mix(in oklch, var(--err) 14%, var(--paper))',
                          color: 'color-mix(in oklch, var(--err) 70%, black)',
                          fontSize: 9,
                          letterSpacing: '0.04em',
                          textTransform: 'uppercase',
                        }}
                      >
                        {t('gateways.statusChip.revoked')}
                      </span>
                    )}
                  </div>
                </div>
              </Link>
            );
          })}
          {list.length === 0 && !gateways.isLoading && (
            <div className="empty" style={{ padding: 30, textAlign: 'center' }}>
              {t('gateways.empty')}
            </div>
          )}
        </nav>
      </aside>

      <div style={{ minWidth: 0, height: 'calc(100vh - 48px)', overflow: 'auto' }}>
        <Outlet />
      </div>

      <QuickCreateSheet
        open={open}
        onClose={() => {
          setOpen(false);
          resetForm();
        }}
        title={t('gateways.claimGateway')}
        onSubmit={onClaim}
        busy={claim.isPending}
      >
        <div className="mono-tiny" style={{ color: 'var(--ink-3)', marginBottom: 6 }}>
          {t('gateways.claim.intro')}
        </div>
        <label className="field">
          <span className="label">{t('gateways.claim.serialLabel')}</span>
          <input
            className="input mono"
            autoFocus
            required
            placeholder="GW-12ab34"
            value={serial}
            onChange={(e) => onSerialChange(e.target.value)}
          />
        </label>
        <label className="field">
          <span className="label">{t('gateways.claim.tokenInputLabel')}</span>
          <input
            className="input mono"
            required
            placeholder="XK7P4NQS2H8M9XT3"
            value={claimToken}
            onChange={(e) => onTokenChange(e.target.value)}
          />
          <span className="mono-tiny" style={{ marginTop: 4, color: 'var(--ink-3)' }}>
            {t('gateways.claim.tokenInputHint')}
          </span>
        </label>
        <label className="field">
          <span className="label">{t('gateways.nameLabel')}</span>
          <input
            className="input"
            value={name}
            onChange={(e) => setName(e.target.value)}
            placeholder={t('gateways.namePlaceholder') ?? ''}
          />
        </label>
        {claimError && (
          <div
            className="mono-tiny"
            style={{
              padding: '8px 10px',
              borderRadius: 4,
              color: 'var(--err)',
              background: 'color-mix(in oklch, var(--err) 10%, var(--paper))',
              border: '1px solid color-mix(in oklch, var(--err) 30%, var(--line))',
            }}
          >
            {claimError}
          </div>
        )}
      </QuickCreateSheet>
    </div>
  );
}
