// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createFileRoute } from '@tanstack/react-router';
import { useState } from 'react';
import { Brand } from '../components/shell/Brand.js';
import { signIn } from '../lib/auth.js';
import { sameSitePath } from '../lib/same-site-path.js';

export const Route = createFileRoute('/_auth/login')({
  // As the link has it, whatever it is: checked where it is used, below.
  validateSearch: (s: Record<string, unknown>): { redirect?: unknown } =>
    'redirect' in s ? { redirect: s.redirect } : {},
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
      window.location.href = sameSitePath(search.redirect);
    } finally {
      setBusy(false);
    }
  };

  return (
    <form className="auth-card" onSubmit={submit}>
      <Brand />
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
