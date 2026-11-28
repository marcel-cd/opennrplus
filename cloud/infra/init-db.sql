-- SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
-- SPDX-License-Identifier: Apache-2.0

-- Initial Postgres bootstrap. Drizzle owns the schema; only extensions here.
CREATE EXTENSION IF NOT EXISTS pgcrypto;
