// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Global, Module } from '@nestjs/common';
import { env } from '../config/env.js';
import { createDb, type Db } from './client.js';
import { DB } from './db.token.js';

export { DB };

@Global()
@Module({
  providers: [
    {
      provide: DB,
      useFactory: (): Db => createDb(env.DATABASE_URL),
    },
  ],
  exports: [DB],
})
export class DbModule {}
