// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { FormEvent, ReactNode } from 'react';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { Backdrop } from '../Backdrop.js';
import { IconClose } from '../shell/Icons.js';

export interface QuickCreateSheetProps {
  open: boolean;
  onClose: () => void;
  title: string;
  children: ReactNode; // form fields (plus the onSubmit form wrapper provides default submit)
  onSubmit: (e: FormEvent<HTMLFormElement>) => void | Promise<void>;
  submitLabel?: string;
  busy?: boolean;
}

export function QuickCreateSheet({
  open,
  onClose,
  title,
  children,
  onSubmit,
  submitLabel,
  busy,
}: QuickCreateSheetProps) {
  const { t } = useTranslation();
  const [error, setError] = useState<string | null>(null);

  if (!open) return null;

  const handleSubmit = async (e: FormEvent<HTMLFormElement>) => {
    setError(null);
    try {
      await onSubmit(e);
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    }
  };

  return (
    <Backdrop className="quickcreate-overlay" onDismiss={onClose}>
      <form className="quickcreate-sheet" onSubmit={handleSubmit}>
        <div className="row between" style={{ alignItems: 'center' }}>
          <h2 style={{ margin: 0, fontSize: 16, fontWeight: 600 }}>{title}</h2>
          <button type="button" className="iconbtn" onClick={onClose} aria-label={t('form.close')}>
            <IconClose />
          </button>
        </div>
        <div style={{ display: 'flex', flexDirection: 'column', gap: 10, marginTop: 14 }}>
          {children}
        </div>
        {error && <div className="error-inline">{error}</div>}
        <div className="row" style={{ gap: 8, justifyContent: 'flex-end', marginTop: 14 }}>
          <button type="button" className="btn ghost" onClick={onClose} disabled={busy}>
            {t('form.cancel')}
          </button>
          <button type="submit" className="btn primary" disabled={busy}>
            {submitLabel ?? t('form.create')}
          </button>
        </div>
      </form>
    </Backdrop>
  );
}
