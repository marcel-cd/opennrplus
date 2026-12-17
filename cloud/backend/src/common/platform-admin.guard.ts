// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { timingSafeEqual } from 'node:crypto';
import { type CanActivate, type ExecutionContext, Injectable, Logger } from '@nestjs/common';
import { env } from '../config/env.js';

/**
 * Guards the admin surface `/api/admin/*` — the node registry (factory-cli,
 * lab tool) and the network (`/api/admin/network`):
 * `Authorization: Bearer <token>` against `PLATFORM_ADMIN_TOKEN`,
 * compared in constant time. Fail-closed: an empty token refuses all.
 */
@Injectable()
export class PlatformAdminGuard implements CanActivate {
  private readonly log = new Logger('PlatformAdminGuard');

  canActivate(ctx: ExecutionContext): boolean {
    const expected = env.PLATFORM_ADMIN_TOKEN;
    if (!expected) {
      this.log.warn('PLATFORM_ADMIN_TOKEN is unset — refusing platform-admin request');
      return false;
    }

    const req = ctx.switchToHttp().getRequest<{
      headers: Record<string, string | undefined>;
    }>();
    const header = req.headers.authorization;
    if (typeof header !== 'string' || !header.startsWith('Bearer ')) return false;
    const candidate = header.slice('Bearer '.length).trim();
    if (candidate.length === 0) return false;

    const a = Buffer.from(candidate, 'utf8');
    const b = Buffer.from(expected, 'utf8');
    if (a.length !== b.length) return false;
    return timingSafeEqual(a, b);
  }
}
