// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.token.js';
import { SecretBox } from './secret-box.js';
import { countUnopened, encryptPlain } from './secrets-convert.js';

/**
 * At the backend's start: the secrets of rows written before are encrypted
 * (secrets-convert.ts), and the ones that do not open with this key are
 * counted. Only the numbers are logged.
 */
@Injectable()
export class SecretsAtRestService implements OnModuleInit {
  private readonly log = new Logger('Secrets');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(SecretBox) private readonly box: SecretBox,
  ) {}

  async onModuleInit(): Promise<void> {
    const done = await encryptPlain(this.db, this.box);
    if (done.network + done.records > 0) {
      this.log.log(
        `encrypted at rest what was plain: ${done.network} network row(s), ${done.records} join record(s)`,
      );
    }
    const unopened = await countUnopened(this.db, this.box);
    if (unopened > 0) {
      this.log.warn(
        `${unopened} secret(s) in the database do not open with SECRETS_KEY (another key): ` +
          'they read as missing until the gateways report them again',
      );
    }
  }
}
