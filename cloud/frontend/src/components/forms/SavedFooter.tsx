// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

// Ported from design/components/Forms.jsx — the bottom-sticky action bar that
// appears whenever the user has pending edits (or is filling in a draft).
//
// States:
//   - 'clean'   : hidden
//   - 'dirty'   : "Revert" + "Save changes"
//   - 'draft'   : "Discard draft" + "Create <entity>"
//   - 'saving'  : primary button shows a spinner-ish label

import { useTranslation } from 'react-i18next';

export type DraftState = 'clean' | 'dirty' | 'draft' | 'saving';

interface SavedFooterProps {
  state: DraftState;
  /** Label for the primary action in `dirty` state. Default: "Save changes" */
  saveLabel?: string;
  /** Label for the primary action in `draft` state. Default: "Create" */
  createLabel?: string;
  /** Label for the secondary (revert/discard) action. */
  revertLabel?: string;
  /** Short human string shown on the left, e.g. "3 changes pending". */
  summary?: string;
  onPrimary: () => void;
  onSecondary: () => void;
}

export function SavedFooter({
  state,
  saveLabel,
  createLabel,
  revertLabel,
  summary,
  onPrimary,
  onSecondary,
}: SavedFooterProps) {
  const { t } = useTranslation();
  if (state === 'clean') return null;

  const isDraft = state === 'draft';
  const busy = state === 'saving';

  return (
    <output
      className="saved-footer"
      aria-live="polite"
      style={{
        position: 'sticky',
        bottom: 0,
        background: 'var(--paper)',
        borderTop: `1px solid ${isDraft ? '#d0a020' : 'var(--line)'}`,
        padding: '12px 24px',
        display: 'flex',
        alignItems: 'center',
        gap: 12,
        marginTop: 16,
        boxShadow: '0 -2px 8px rgba(0,0,0,0.04)',
      }}
    >
      <span
        className={`chip ${isDraft ? '' : 'warn'}`}
        style={{
          fontSize: 10,
          background: isDraft ? '#fce8a0' : '#fef5d8',
          borderColor: isDraft ? '#a38815' : '#e0c060',
        }}
      >
        {isDraft ? t('draft.draft') : t('draft.edited')}
      </span>
      {summary && (
        <span className="mono-tiny" style={{ color: 'var(--ink-2)' }}>
          {summary}
        </span>
      )}
      <div className="grow" style={{ flex: 1 }} />
      <button type="button" className="btn ghost sm" onClick={onSecondary} disabled={busy}>
        {revertLabel ?? (isDraft ? t('draft.discard') : t('draft.revert'))}
      </button>
      <button type="button" className="btn primary" onClick={onPrimary} disabled={busy}>
        {busy
          ? t('form.saving')
          : isDraft
            ? (createLabel ?? t('form.create'))
            : (saveLabel ?? t('form.save'))}
      </button>
    </output>
  );
}
