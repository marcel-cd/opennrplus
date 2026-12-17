// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  All,
  Controller,
  Global,
  Inject,
  Injectable,
  Logger,
  Module,
  type OnApplicationBootstrap,
  Req,
  Res,
} from '@nestjs/common';
import type { FastifyReply, FastifyRequest } from 'fastify';
import { env } from '../config/env.js';
import type { Db } from '../db/client.js';
import { DB, DbModule } from '../db/db.module.js';
import { type AuthInstance, createAuth } from './auth.instance.js';
import { seedOperator } from './operator-seed.js';

export const AUTH = Symbol('AUTH');

@Controller('auth')
class AuthController {
  constructor(@Inject(AUTH) private readonly auth: AuthInstance) {}

  // Better-Auth owns every path under /auth/*; the global prefix makes them
  // /api/auth/* (Better-Auth's client default).
  @All('*')
  async handle(@Req() req: FastifyRequest, @Res() reply: FastifyReply) {
    const url = new URL(req.url, `http://${req.headers.host ?? 'localhost'}`);
    const headers = new Headers();
    for (const [k, v] of Object.entries(req.headers)) {
      if (Array.isArray(v)) headers.set(k, v.join(', '));
      else if (typeof v === 'string') headers.set(k, v);
    }

    const body =
      req.method === 'GET' || req.method === 'HEAD' ? undefined : JSON.stringify(req.body ?? {});

    const response = await this.auth.handler(
      new Request(url, { method: req.method, headers, body }),
    );

    reply.status(response.status);
    response.headers.forEach((value, key) => {
      reply.header(key, value);
    });
    reply.send(await response.text());
  }
}

@Injectable()
class OperatorSeedService implements OnApplicationBootstrap {
  private readonly log = new Logger('OperatorSeed');

  constructor(@Inject(AUTH) private readonly auth: AuthInstance) {}

  async onApplicationBootstrap(): Promise<void> {
    if (!env.OPERATOR_EMAIL || !env.OPERATOR_PASSWORD) {
      this.log.warn('OPERATOR_EMAIL / OPERATOR_PASSWORD unset — no operator account seeded');
      return;
    }
    try {
      const outcome = await seedOperator(this.auth, {
        email: env.OPERATOR_EMAIL,
        password: env.OPERATOR_PASSWORD,
        name: env.OPERATOR_NAME,
      });
      if (outcome !== 'unchanged') this.log.log(`operator ${env.OPERATOR_EMAIL}: ${outcome}`);
    } catch (err) {
      // A missing schema (migrations not run) must not keep the API down.
      this.log.error(`operator seed failed: ${(err as Error).message}`);
    }
  }
}

@Global()
@Module({
  imports: [DbModule],
  controllers: [AuthController],
  providers: [
    {
      provide: AUTH,
      inject: [DB],
      useFactory: (db: Db): AuthInstance =>
        createAuth({
          db,
          secret: env.AUTH_SECRET,
          trustedOrigins: env.AUTH_TRUSTED_ORIGINS,
          baseURL: env.PUBLIC_URL,
        }),
    },
    OperatorSeedService,
  ],
  exports: [AUTH],
})
export class AuthModule {}
