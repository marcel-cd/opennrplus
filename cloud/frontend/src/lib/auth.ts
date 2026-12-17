// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { createAuthClient } from 'better-auth/react';
import { API_URL } from './api.js';

// Better-Auth posts to `${baseURL}/api/auth/*`; same-origin in dev.
export const authClient = createAuthClient({
  baseURL: API_URL || window.location.origin,
  fetchOptions: { credentials: 'include' },
});

export const useSession = authClient.useSession;
export const signIn = authClient.signIn;
export const signOut = authClient.signOut;
