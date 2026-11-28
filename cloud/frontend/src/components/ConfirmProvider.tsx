// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createContext, useCallback, useContext, useEffect, useRef, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { Backdrop } from './Backdrop.js';

// Hand-rolled replacement for `window.confirm()` so we render a real modal
// in the app's design language. Pop-up blockers don't touch this; the
// resolved boolean is what callers await.

interface ConfirmOptions {
  title: string;
  message?: string;
  confirmLabel?: string;
  cancelLabel?: string;
  // Renders the confirm button in the err palette — for delete / destructive
  // ops where the user should pause before clicking through.
  danger?: boolean;
}

type Resolver = (ok: boolean) => void;

interface PendingConfirm {
  // Keys the dialog so each queued confirm mounts fresh (and refocuses).
  id: number;
  options: ConfirmOptions;
  resolve: Resolver;
}

const ConfirmContext = createContext<((opts: ConfirmOptions) => Promise<boolean>) | null>(null);

export function ConfirmProvider({ children }: { children: React.ReactNode }) {
  const [pending, setPending] = useState<PendingConfirm | null>(null);
  // Queue any confirms that arrive while another is already on-screen so
  // they fire one-after-another instead of dropping.
  const queueRef = useRef<PendingConfirm[]>([]);
  const nextIdRef = useRef(0);

  const confirm = useCallback((opts: ConfirmOptions): Promise<boolean> => {
    return new Promise<boolean>((resolve) => {
      const entry: PendingConfirm = { id: nextIdRef.current++, options: opts, resolve };
      setPending((cur) => {
        if (cur) {
          queueRef.current.push(entry);
          return cur;
        }
        return entry;
      });
    });
  }, []);

  const close = useCallback(
    (ok: boolean) => {
      if (!pending) return;
      pending.resolve(ok);
      const next = queueRef.current.shift() ?? null;
      setPending(next);
    },
    [pending],
  );

  return (
    <ConfirmContext.Provider value={confirm}>
      {children}
      {pending && <ConfirmDialog key={pending.id} options={pending.options} onClose={close} />}
    </ConfirmContext.Provider>
  );
}

export function useConfirm(): (opts: ConfirmOptions) => Promise<boolean> {
  const ctx = useContext(ConfirmContext);
  if (!ctx) {
    // Safety net — `confirm` is essential, so don't silently no-op. Throwing
    // here forces wiring the provider.
    throw new Error('useConfirm() called outside <ConfirmProvider>');
  }
  return ctx;
}

function ConfirmDialog({
  options,
  onClose,
}: {
  options: ConfirmOptions;
  onClose: (ok: boolean) => void;
}) {
  const { t } = useTranslation();
  const confirmRef = useRef<HTMLButtonElement | null>(null);

  // Autofocus the confirm button so Enter wires through. ESC = cancel (Backdrop).
  useEffect(() => {
    confirmRef.current?.focus();
  }, []);

  const confirmLabel = options.confirmLabel ?? t('common.confirm');
  const cancelLabel = options.cancelLabel ?? t('common.cancel');

  return (
    <Backdrop
      onDismiss={() => onClose(false)}
      style={{
        position: 'fixed',
        inset: 0,
        zIndex: 100,
        background: 'rgba(10, 10, 10, 0.45)',
        display: 'grid',
        placeItems: 'center',
        padding: 20,
      }}
    >
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby="confirm-title"
        style={{
          maxWidth: 460,
          width: '100%',
          background: 'var(--paper)',
          border: '1px solid var(--line)',
          borderRadius: 8,
          boxShadow: '0 24px 64px rgba(0, 0, 0, 0.35)',
          overflow: 'hidden',
        }}
      >
        <div style={{ padding: '18px 22px', borderBottom: '1px solid var(--line)' }}>
          <div id="confirm-title" style={{ fontSize: 16, fontWeight: 600 }}>
            {options.title}
          </div>
        </div>
        {options.message && (
          <div
            style={{
              padding: '16px 22px',
              fontSize: 13,
              color: 'var(--ink-1)',
              lineHeight: 1.5,
            }}
          >
            {options.message}
          </div>
        )}
        <div
          className="row"
          style={{
            padding: '12px 22px',
            gap: 8,
            justifyContent: 'flex-end',
            background: 'var(--paper-2)',
            borderTop: '1px solid var(--line)',
          }}
        >
          <button type="button" className="btn sm" onClick={() => onClose(false)}>
            {cancelLabel}
          </button>
          <button
            ref={confirmRef}
            type="button"
            className={options.danger ? 'btn sm' : 'btn sm primary'}
            onClick={() => onClose(true)}
            style={
              options.danger
                ? {
                    background: 'color-mix(in oklch, var(--err) 80%, black)',
                    color: 'var(--paper)',
                    borderColor: 'color-mix(in oklch, var(--err) 80%, black)',
                  }
                : undefined
            }
          >
            {confirmLabel}
          </button>
        </div>
      </div>
    </Backdrop>
  );
}
