// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Form fields that change the scenario when a value is done: on Enter or
// when the field is left, not at every key (a half-typed number is not a
// line yet). Escape takes the value back.

import { type KeyboardEvent, type ReactNode, useEffect, useId, useState } from 'react';

interface FieldProps {
  label: ReactNode;
  hint?: ReactNode;
  children: (id: string) => ReactNode;
}

export function Field({ label, hint, children }: FieldProps) {
  const id = useId();
  return (
    <div className="field">
      <label htmlFor={id}>{label}</label>
      {children(id)}
      {hint ? <span className="field-hint">{hint}</span> : null}
    </div>
  );
}

function useDraft<T>(value: T, show: (v: T) => string) {
  const [draft, setDraft] = useState(show(value));
  useEffect(() => setDraft(show(value)), [value, show]);
  return [draft, setDraft] as const;
}

const keys = (reset: () => void) => (e: KeyboardEvent<HTMLInputElement>) => {
  if (e.key === 'Enter') e.currentTarget.blur();
  if (e.key === 'Escape') {
    reset();
    e.currentTarget.blur();
  }
};

const showNum = (v: number) => String(v);

interface NumProps {
  id: string;
  value: number;
  min?: number;
  max?: number;
  step?: number;
  onCommit: (v: number) => void;
  disabled?: boolean;
  label?: string; // for a field without a visible label
}

export function NumberInput({ id, value, min, max, step, onCommit, disabled, label }: NumProps) {
  const [draft, setDraft] = useDraft(value, showNum);
  const commit = () => {
    const v = Number(draft);
    const ok =
      draft.trim() !== '' &&
      Number.isFinite(v) &&
      (min === undefined || v >= min) &&
      (max === undefined || v <= max);
    if (ok && v !== value) onCommit(v);
    else setDraft(String(value));
  };
  return (
    <input
      id={id}
      type="number"
      inputMode="decimal"
      value={draft}
      min={min}
      max={max}
      step={step ?? 'any'}
      disabled={disabled}
      aria-label={label}
      onChange={(e) => setDraft(e.target.value)}
      onBlur={commit}
      onKeyDown={keys(() => setDraft(String(value)))}
    />
  );
}

interface TextProps {
  id: string;
  value: string;
  valid?: (s: string) => boolean;
  onCommit: (s: string) => void;
  list?: string;
  label?: string;
  mono?: boolean;
}

const showText = (s: string) => s;

export function TextInput({ id, value, valid, onCommit, list, label, mono }: TextProps) {
  const [draft, setDraft] = useDraft(value, showText);
  const bad = draft !== value && valid !== undefined && !valid(draft);
  const commit = () => {
    if (draft !== value && (valid === undefined || valid(draft))) onCommit(draft);
    else setDraft(value);
  };
  return (
    <input
      id={id}
      type="text"
      value={draft}
      list={list}
      aria-label={label}
      aria-invalid={bad || undefined}
      className={mono ? 'mono' : undefined}
      spellCheck={false}
      onChange={(e) => setDraft(e.target.value)}
      onBlur={commit}
      onKeyDown={keys(() => setDraft(value))}
    />
  );
}

interface TabsProps<T extends string> {
  label: string;
  tabs: readonly { id: T; label: ReactNode }[];
  value: T;
  onChange: (id: T) => void;
  idPrefix: string;
}

/** Tabs as the ARIA pattern has them: arrow keys move between them. */
export function Tabs<T extends string>({ label, tabs, value, onChange, idPrefix }: TabsProps<T>) {
  const move = (e: KeyboardEvent<HTMLDivElement>) => {
    const at = tabs.findIndex((t) => t.id === value);
    const d = e.key === 'ArrowRight' ? 1 : e.key === 'ArrowLeft' ? -1 : 0;
    if (d === 0) return;
    const next = tabs[(at + d + tabs.length) % tabs.length]!;
    onChange(next.id);
    document.getElementById(`${idPrefix}-tab-${next.id}`)?.focus();
  };
  return (
    <div className="tabs" role="tablist" aria-label={label} onKeyDown={move}>
      {tabs.map((t) => (
        <button
          key={t.id}
          id={`${idPrefix}-tab-${t.id}`}
          type="button"
          role="tab"
          aria-selected={t.id === value}
          aria-controls={`${idPrefix}-panel`}
          tabIndex={t.id === value ? 0 : -1}
          onClick={() => onChange(t.id)}
        >
          {t.label}
        </button>
      ))}
    </div>
  );
}
