// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Global, Module } from '@nestjs/common';
import { env } from '../config/env.js';
import { SecretBox } from './secret-box.js';
import { SecretsAtRestService } from './secrets-at-rest.service.js';

/**
 * The secrets' key (SECRETS_KEY) for every service that keeps or reads one;
 * at the start, the rows written before are encrypted.
 */
@Global()
@Module({
  providers: [
    { provide: SecretBox, useFactory: (): SecretBox => new SecretBox(env.SECRETS_KEY) },
    SecretsAtRestService,
  ],
  exports: [SecretBox],
})
export class SecretsModule {}
