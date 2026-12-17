// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import 'reflect-metadata';
import fastifyCookie from '@fastify/cookie';
import fastifyCors from '@fastify/cors';
import fastifyHelmet from '@fastify/helmet';
import { ForbiddenException } from '@nestjs/common';
import { NestFactory } from '@nestjs/core';
import { FastifyAdapter, type NestFastifyApplication } from '@nestjs/platform-fastify';
import { IoAdapter } from '@nestjs/platform-socket.io';
import { DocumentBuilder, SwaggerModule } from '@nestjs/swagger';
import { FIRMWARE_IMAGE_MAX, GATEWAY_IMAGE_MAX } from '@opennrplus/shared';
import { Logger } from 'nestjs-pino';
import { AppModule } from './app.module.js';
import { env } from './config/env.js';

async function bootstrap() {
  const app = await NestFactory.create<NestFastifyApplication>(
    AppModule,
    new FastifyAdapter({ trustProxy: true }),
    { bufferLogs: true },
  );

  app.useLogger(app.get(Logger));
  // Everything under /api so Vite proxies one prefix in dev and the UI and
  // API share an origin (no cross-site cookie edge cases).
  app.setGlobalPrefix('api');

  await app.register(fastifyCookie);
  await app.register(fastifyHelmet, { contentSecurityPolicy: false });

  // The gateway enrol body is raw protobuf; hand the buffer to the route.
  // Enrol payloads are < 1 KB; the limit is a DoS guard.
  const fastify = app.getHttpAdapter().getInstance();
  fastify.addContentTypeParser(
    'application/x-protobuf',
    { parseAs: 'buffer', bodyLimit: 16 * 1024 },
    (_req, body, done) => done(null, body),
  );
  // A node update file or a gateway image, the file as it is. The limit is
  // a DoS guard a little above the larger of the two: each route checks
  // its own and says why a file is too big.
  fastify.addContentTypeParser(
    'application/octet-stream',
    { parseAs: 'buffer', bodyLimit: Math.max(FIRMWARE_IMAGE_MAX, GATEWAY_IMAGE_MAX) + 64 * 1024 },
    (_req, body, done) => done(null, body),
  );

  await app.register(fastifyCors, {
    credentials: true,
    origin: (origin, cb) => {
      if (!origin || env.AUTH_TRUSTED_ORIGINS.includes(origin)) return cb(null, true);
      // A plain Error surfaces as a bare 500; say what was refused.
      return cb(
        new ForbiddenException(`origin ${origin} not allowed — add it to AUTH_TRUSTED_ORIGINS`),
        false,
      );
    },
  });

  // OpenAPI / Swagger UI at /api/docs: routes and auth only (bodies are
  // validated by ZodValidationPipe, which Swagger can't see).
  const apiDocs = new DocumentBuilder()
    .setTitle('OpenNR+ Cloud API')
    .setDescription(
      'Operator REST surface. Bodies are validated against the Zod schemas in `@opennrplus/shared`; generated, never edit by hand.',
    )
    .setVersion('1')
    .addCookieAuth('better-auth.session_token')
    .addBearerAuth({ type: 'http', scheme: 'bearer' }, 'platform-admin')
    .build();
  SwaggerModule.setup('api/docs', app, SwaggerModule.createDocument(app, apiDocs), {
    useGlobalPrefix: false,
  });

  // Socket.IO on the same server (/api/realtime).
  app.useWebSocketAdapter(new IoAdapter(app));

  await app.listen(env.BACKEND_PORT, env.BACKEND_HOST);
  app.get(Logger).log(`backend listening on http://${env.BACKEND_HOST}:${env.BACKEND_PORT}`);
}

bootstrap().catch((err) => {
  console.error('bootstrap failed:', err);
  process.exit(1);
});
