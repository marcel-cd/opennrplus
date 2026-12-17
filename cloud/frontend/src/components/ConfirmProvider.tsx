// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createContext, useCallback, useContext, useEffect, useRef, useState } from 'react';
import { Backdrop } from './Backdrop.js';

// Hand-rolled replacement for `window.confirm()` and `window.prompt()` so we
// render a real modal in the app's design language. Pop-up blockers don't
// touch this; the resolved answer is what callers await.

interface ConfirmOptions {
  title: string;
  message?: string;
  confirmLabel?: string;
  cancelLabel?: string;
  // Renders the confirm button in the err palette — for delete / destructive
  // ops where the user should pause before clicking through.
  danger?: boolean;
  // A text to enter (usePrompt()): its label and what it starts with.
  input?: { label: string; value: string };
}

type Resolver = (ok: boolean, value: string) => void;

interface PendingConfirm {
  // Keys the dialog so each queued confirm mounts fresh (and refocuses).
  id: number;
  options: ConfirmOptions;
  resolve: Resolver;
}

type Ask = (opts: ConfirmOptions) => Promise<{ ok: boolean; value: string }>;
const ConfirmContext = createContext<Ask | null>(null);

export function ConfirmProvider({ children }: { children: React.ReactNode }) {
  const [pending, setPending] = useState<PendingConfirm | null>(null);
  // Queue any confirms that arrive while another is already on-screen so
  // they fire one-after-another instead of dropping.
  const queueRef = useRef<PendingConfirm[]>([]);
  const nextIdRef = useRef(0);

  const confirm = useCallback((opts: ConfirmOptions) => {
    return new Promise<{ ok: boolean; value: string }>((resolve) => {
      const entry: PendingConfirm = {
        id: nextIdRef.current++,
        options: opts,
        resolve: (ok, value) => resolve({ ok, value }),
      };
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
    (ok: boolean, value = '') => {
      if (!pending) return;
      pending.resolve(ok, value);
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

function useAsk(): Ask {
  const ctx = useContext(ConfirmContext);
  if (!ctx) {
    // Safety net — `confirm` is essential, so don't silently no-op. Throwing
    // here forces wiring the provider.
    throw new Error('useConfirm() called outside <ConfirmProvider>');
  }
  return ctx;
}

export function useConfirm(): (opts: ConfirmOptions) => Promise<boolean> {
  const ask = useAsk();
  return useCallback((opts) => ask(opts).then((a) => a.ok), [ask]);
}

/** A text to enter in the app's dialog: what was entered, null when cancelled. */
export function usePrompt(): (
  opts: ConfirmOptions & { input: { label: string; value: string } },
) => Promise<string | null> {
  const ask = useAsk();
  return useCallback((opts) => ask(opts).then((a) => (a.ok ? a.value : null)), [ask]);
}

function ConfirmDialog({
  options,
  onClose,
}: {
  options: ConfirmOptions;
  onClose: (ok: boolean, value?: string) => void;
}) {
  const confirmRef = useRef<HTMLButtonElement | null>(null);
  const inputRef = useRef<HTMLInputElement | null>(null);
  const [value, setValue] = useState(options.input?.value ?? '');

  // Autofocus the text, else the confirm button, so Enter wires through.
  // ESC = cancel (Backdrop).
  useEffect(() => {
    if (inputRef.current) inputRef.current.select();
    else confirmRef.current?.focus();
  }, []);

  const confirmLabel = options.confirmLabel ?? 'OK';
  const cancelLabel = options.cancelLabel ?? 'Cancel';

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
          background: 'var(--surface)',
          border: '1px solid var(--border)',
          borderRadius: 12,
          boxShadow: '0 24px 64px rgba(0, 0, 0, 0.35)',
          overflow: 'hidden',
        }}
      >
        <div style={{ padding: '18px 22px', borderBottom: '1px solid var(--border)' }}>
          <div id="confirm-title" style={{ fontSize: 16, fontWeight: 600 }}>
            {options.title}
          </div>
        </div>
        {options.message && (
          <div
            style={{
              padding: '16px 22px',
              fontSize: 13,
              color: 'var(--text-2)',
              lineHeight: 1.5,
            }}
          >
            {options.message}
          </div>
        )}
        {options.input && (
          <form
            style={{ padding: '16px 22px', display: 'grid', gap: 6 }}
            onSubmit={(e) => {
              e.preventDefault();
              onClose(true, value);
            }}
          >
            <label htmlFor="confirm-input" style={{ fontSize: 13, color: 'var(--text-2)' }}>
              {options.input.label}
            </label>
            <input
              id="confirm-input"
              ref={inputRef}
              className="field"
              value={value}
              onChange={(e) => setValue(e.target.value)}
            />
          </form>
        )}
        <div
          style={{
            display: 'flex',
            padding: '12px 22px',
            gap: 8,
            justifyContent: 'flex-end',
            background: 'var(--surface-2)',
            borderTop: '1px solid var(--border)',
          }}
        >
          <button type="button" className="btn small" onClick={() => onClose(false)}>
            {cancelLabel}
          </button>
          <button
            ref={confirmRef}
            type="button"
            className={options.danger ? 'btn small danger' : 'btn small primary'}
            onClick={() => onClose(true, value)}
          >
            {confirmLabel}
          </button>
        </div>
      </div>
    </Backdrop>
  );
}
