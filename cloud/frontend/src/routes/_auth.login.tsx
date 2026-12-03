// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { useState } from 'react';
import { signIn } from '../lib/auth.js';

export const Route = createFileRoute('/_auth/login')({
  validateSearch: (s: Record<string, unknown>): { redirect?: string } =>
    typeof s.redirect === 'string' ? { redirect: s.redirect } : {},
  component: LoginPage,
});

function LoginPage() {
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
        setError(res.error.message ?? 'Sign-in failed.');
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
        <b>OpenNR+</b>
        <span>Cloud</span>
      </div>
      <h1 style={{ fontSize: 20 }}>Sign in</h1>
      <span className="hint">The operator account of this cloud (OPERATOR_EMAIL in its .env).</span>
      <label className="lbl">
        <span>Email</span>
        <input
          className="field"
          type="email"
          autoComplete="email"
          required
          value={email}
          onChange={(e) => setEmail(e.target.value)}
        />
      </label>
      <label className="lbl">
        <span>Password</span>
        <input
          className="field"
          type="password"
          autoComplete="current-password"
          required
          minLength={10}
          value={password}
          onChange={(e) => setPassword(e.target.value)}
        />
      </label>
      {error && <span className="error-text">{error}</span>}
      <button className="btn primary" type="submit" disabled={busy}>
        Sign in
      </button>
    </form>
  );
}
