// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  type CanActivate,
  createParamDecorator,
  type ExecutionContext,
  Inject,
  Injectable,
  UnauthorizedException,
} from '@nestjs/common';
import type { FastifyRequest } from 'fastify';
import type { AuthInstance } from '../auth/auth.instance.js';
import { AUTH } from '../auth/auth.module.js';

export interface OperatorRequest extends FastifyRequest {
  userId?: string;
  sessionId?: string;
}

/** Copy the request headers into a fetch `Headers` for Better-Auth. */
export function toFetchHeaders(raw: Record<string, string | string[] | undefined>): Headers {
  const headers = new Headers();
  for (const [k, v] of Object.entries(raw)) {
    if (Array.isArray(v)) headers.set(k, v.join(', '));
    else if (typeof v === 'string') headers.set(k, v);
  }
  return headers;
}

/**
 * The operator surface. No tenant or master roles: there is one account
 * and one network, so a valid Better-Auth session
 * (cookie) is all it takes. Stamps `userId` for audit records.
 */
@Injectable()
export class OperatorGuard implements CanActivate {
  constructor(@Inject(AUTH) private readonly auth: AuthInstance) {}

  async canActivate(ctx: ExecutionContext): Promise<boolean> {
    const req = ctx.switchToHttp().getRequest<OperatorRequest>();
    const session = await this.auth.api.getSession({ headers: toFetchHeaders(req.headers) });
    if (!session) throw new UnauthorizedException('no session');
    req.userId = session.user.id;
    req.sessionId = session.session.id;
    return true;
  }
}

/** The operator's user id; only valid behind `OperatorGuard`. */
export const OperatorId = createParamDecorator((_data: unknown, ctx: ExecutionContext): string => {
  const req = ctx.switchToHttp().getRequest<OperatorRequest>();
  if (!req.userId) throw new UnauthorizedException();
  return req.userId;
});
