// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// In dev API_URL is empty: same-origin requests, Vite proxies /api to the
// backend. In prod set VITE_API_URL to the API host.
export const API_URL: string = import.meta.env.VITE_API_URL ?? '';

export class ApiError extends Error {
  constructor(
    public readonly status: number,
    public readonly body: unknown,
    message?: string,
  ) {
    super(message ?? `API ${status}`);
  }
}

async function request<T>(path: string, init: RequestInit = {}): Promise<T> {
  const headers = new Headers(init.headers);
  if (init.body && !headers.has('Content-Type')) headers.set('Content-Type', 'application/json');

  // All backend routes live under `/api` (NestJS globalPrefix).
  const res = await fetch(`${API_URL}/api${path}`, {
    ...init,
    credentials: 'include',
    headers,
  });

  if (res.status === 204) return undefined as T;

  const text = await res.text();
  const body: unknown = text ? JSON.parse(text) : undefined;

  if (!res.ok) {
    throw new ApiError(res.status, body, errorText(body));
  }
  return body as T;
}

export const api = {
  get: <T>(path: string) => request<T>(path),
  post: <T>(path: string, body: unknown) =>
    request<T>(path, { method: 'POST', body: JSON.stringify(body) }),
  patch: <T>(path: string, body: unknown) =>
    request<T>(path, { method: 'PATCH', body: JSON.stringify(body) }),
  put: <T>(path: string, body: unknown) =>
    request<T>(path, { method: 'PUT', body: JSON.stringify(body) }),
  delete: (path: string) => request<void>(path, { method: 'DELETE' }),
  /** A file as it is (a firmware image). */
  postBytes: <T>(path: string, body: Blob) =>
    request<T>(path, {
      method: 'POST',
      body,
      headers: { 'Content-Type': 'application/octet-stream' },
    }),
};

/** The backend's reason: a field's (ZodValidationPipe), else its message. */
function errorText(body: unknown): string | undefined {
  const b = body as { message?: unknown; issues?: { fieldErrors?: Record<string, string[]> } };
  const fields = Object.entries(b?.issues?.fieldErrors ?? {}).map(
    ([k, v]) => `${k}: ${v.join(', ')}`,
  );
  if (fields.length) return fields.join('; ');
  return typeof b?.message === 'string' ? b.message : undefined;
}
