// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { signIn } from '../lib/auth.js';

export const Route = createFileRoute('/_auth/login')({
  validateSearch: (s: Record<string, unknown>): { redirect?: string } =>
    typeof s.redirect === 'string' ? { redirect: s.redirect } : {},
  component: LoginPage,
});

function LoginPage() {
  const { t } = useTranslation();
  const search = Route.useSearch();
  const [email, setEmail] = useState('');
  const [password, setPassword] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const submit = async (e: React.FormEvent) => {
    e.preventDefault();
    setBusy(true);
    setError(null);
    try {
      const res = await signIn.email({ email, password });
      if (res.error) {
        console.error('sign-in error:', res.error);
        setError(res.error.message ?? t('auth.login.error'));
        return;
      }
      // Full reload so the session cookie is there for the _admin guard.
      window.location.href = search.redirect ?? '/';
    } finally {
      setBusy(false);
    }
  };

  return (
    <form className="auth-card" onSubmit={submit}>
      <div className="brand">
        <div className="mark" />
        <div className="name">OpenNR+</div>
      </div>
      <h1>{t('auth.login.title')}</h1>
      <p className="subtitle">{t('auth.login.subtitle')}</p>

      <label className="field">
        <span className="label">{t('auth.login.emailLabel')}</span>
        <input
          className="input"
          type="email"
          autoComplete="email"
          required
          value={email}
          onChange={(e) => setEmail(e.target.value)}
        />
      </label>

      <label className="field">
        <span className="label">{t('auth.login.passwordLabel')}</span>
        <input
          className="input"
          type="password"
          autoComplete="current-password"
          required
          minLength={10}
          value={password}
          onChange={(e) => setPassword(e.target.value)}
        />
      </label>

      {error && <div className="error">{error}</div>}

      <button className="btn primary" type="submit" disabled={busy}>
        {t('auth.login.submit')}
      </button>
    </form>
  );
}
