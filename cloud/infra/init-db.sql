-- SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
-- SPDX-License-Identifier: Apache-2.0

-- Initial Postgres bootstrap. Drizzle owns the schema; only extensions here.
CREATE EXTENSION IF NOT EXISTS pgcrypto;
