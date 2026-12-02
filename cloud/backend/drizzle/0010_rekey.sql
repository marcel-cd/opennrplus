-- Plan 01 5.5 (doc/architecture.md K2): the network's MAC keys by Key Index
-- (TS 103 636-4 6.4.3.1), a second pair while a rekey runs and its phase;
-- the Key Index each node holds.
ALTER TABLE "devices" ADD COLUMN "key_index" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "key_index" integer DEFAULT 0 NOT NULL;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "other_key_index" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "other_integrity_key" "bytea";--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "other_cipher_key" "bytea";--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "rekey_phase" text;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "rekey_phase_at" timestamp with time zone;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "rekey_reason" text;--> statement-breakpoint
ALTER TABLE "network" ADD CONSTRAINT "network_key_index_range" CHECK ("network"."key_index" BETWEEN 0 AND 3 AND ("network"."other_key_index" IS NULL OR "network"."other_key_index" BETWEEN 0 AND 3));