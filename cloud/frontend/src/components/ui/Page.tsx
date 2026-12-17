// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Link } from '@tanstack/react-router';
import type { ReactNode } from 'react';

/** A page: optional crumb back, the title, a line under it, its actions. */
export function Page({
  title,
  sub,
  back,
  actions,
  children,
}: {
  title: ReactNode;
  sub?: ReactNode;
  back?: { to: string; label: string };
  actions?: ReactNode;
  children: ReactNode;
}) {
  return (
    <div className="page">
      {back && (
        <nav aria-label="Breadcrumb" className="crumbs">
          <Link to={back.to}>{back.label}</Link> <span aria-hidden="true">›</span> {title}
        </nav>
      )}
      <div className="page-head">
        <div className="titles">
          <h1>{title}</h1>
          {sub && <span className="sub">{sub}</span>}
        </div>
        {actions && <div className="actions">{actions}</div>}
      </div>
      {children}
    </div>
  );
}

export function Card({
  id,
  title,
  hint,
  aside,
  live,
  muted,
  flush,
  children,
}: {
  /** To scroll to it. */
  id?: string;
  title?: ReactNode;
  hint?: ReactNode;
  aside?: ReactNode;
  live?: boolean;
  muted?: boolean;
  /** No padding: a table fills it. */
  flush?: boolean;
  children?: ReactNode;
}) {
  const head = (title || aside) && (
    <div className="card-head">
      <div className="titles">
        {title && <h2>{title}</h2>}
        {hint && <span className="hint">{hint}</span>}
      </div>
      {aside}
    </div>
  );
  const cls = `card${flush ? '' : ' pad'}${live ? ' live' : ''}${muted ? ' muted' : ''}`;
  return (
    <section id={id} className={cls}>
      {head}
      {children}
    </section>
  );
}

export function Kpi({
  label,
  value,
  unit,
  hint,
}: {
  label: string;
  value: ReactNode;
  unit?: string;
  hint?: ReactNode;
}) {
  return (
    <div className="card kpi">
      <span className="label">{label}</span>
      <span className="v">
        {value} {unit && <span className="u">{unit}</span>}
      </span>
      {hint && <span className="hint">{hint}</span>}
    </div>
  );
}

/** Label / value pairs (a dl); see Fact. */
export function Facts({ children }: { children: ReactNode }) {
  return <dl className="facts">{children}</dl>;
}

/** One pair; a null, undefined or false value is left out. */
export function Fact({ k, children }: { k: ReactNode; children?: ReactNode }) {
  if (children === null || children === undefined || children === false) return null;
  return (
    <>
      <dt>{k}</dt>
      <dd>{children}</dd>
    </>
  );
}

export type Tone = 'ok' | 'warn' | 'err' | 'off' | 'live';

export function Status({ tone, children }: { tone: Tone; children: ReactNode }) {
  return <span className={`status ${tone}`}>{children}</span>;
}

export function Hint({ children }: { children: ReactNode }) {
  return <span className="hint">{children}</span>;
}

export function Empty({ title, children }: { title: string; children?: ReactNode }) {
  return (
    <div className="empty">
      <h2>{title}</h2>
      {children}
    </div>
  );
}

/** Tabs that are links; the current one by its route. */
export function Tabs({ items }: { items: { to: string; label: string; exact?: boolean }[] }) {
  return (
    <nav className="tabs" aria-label="Sections">
      {items.map((t) => (
        <Link
          key={t.to}
          to={t.to}
          className="tab"
          activeOptions={{ exact: t.exact ?? false }}
          activeProps={{ className: 'tab cur', 'aria-current': 'page' }}
        >
          {t.label}
        </Link>
      ))}
    </nav>
  );
}
