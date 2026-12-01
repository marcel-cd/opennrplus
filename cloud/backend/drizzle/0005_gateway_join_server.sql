-- The join moved to the gateways' join servers (plan 3.4a, doc/architecture.md
-- J3): the cloud's own JRC goes with its management requests, the PSK and
-- the OSCORE counters. The registry is keyed by EUI-64; the serial is
-- optional (a node joined Local has none).
ALTER TABLE "node_mgmt_commands" DISABLE ROW LEVEL SECURITY;--> statement-breakpoint
DROP TABLE "node_mgmt_commands" CASCADE;--> statement-breakpoint
DROP TYPE "public"."node_mgmt_status";--> statement-breakpoint
DROP INDEX "node_registry_eui64_unique";--> statement-breakpoint
ALTER TABLE "node_registry" DROP CONSTRAINT "node_registry_pkey";--> statement-breakpoint
ALTER TABLE "node_registry" ADD PRIMARY KEY ("eui64");--> statement-breakpoint
ALTER TABLE "node_registry" ALTER COLUMN "serial" DROP NOT NULL;--> statement-breakpoint
CREATE UNIQUE INDEX "node_registry_serial_unique" ON "node_registry" USING btree ("serial") WHERE "node_registry"."serial" IS NOT NULL;--> statement-breakpoint
ALTER TABLE "node_registry" DROP COLUMN "psk_jrc";--> statement-breakpoint
ALTER TABLE "node_registry" DROP COLUMN "oscore_replay_high_water";--> statement-breakpoint
ALTER TABLE "node_registry" DROP COLUMN "oscore_replay_bitmap";--> statement-breakpoint
ALTER TABLE "node_registry" DROP COLUMN "cloud_oscore_ssn";
