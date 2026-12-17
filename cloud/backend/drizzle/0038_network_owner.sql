-- The network lives in its gateway (doc/architecture.org J3): the network
-- row mirrors the gateway that runs it (its NetworkState), that gateway's
-- id, the operator's requests for new keys; a waiting gateway's hello names
-- its network.
ALTER TABLE "gateway_requests" ADD COLUMN "network_id" bigint;--> statement-breakpoint
ALTER TABLE "gateway_requests" ADD COLUMN "network_nodes" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "owner_gateway_id" uuid;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "owner_restoring" boolean DEFAULT false NOT NULL;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "rekey_requests" integer DEFAULT 0 NOT NULL;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "sink_long_rd_id" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "long_rd_first" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "long_rd_last" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "settings_version" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "nodes" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "state_at" timestamp with time zone;--> statement-breakpoint
ALTER TABLE "network" ADD CONSTRAINT "network_owner_gateway_id_gateways_id_fk" FOREIGN KEY ("owner_gateway_id") REFERENCES "public"."gateways"("id") ON DELETE set null ON UPDATE no action;--> statement-breakpoint
-- An installation made by an older cloud: its network belongs to its first
-- gateway (the lowest sink Long RD ID, not revoked), which keeps running it
-- as its own; the others follow it. Its sink and block are what a
-- replacement board would take over (block b: b x 0x100 .. b x 0x100 + 0xFF).
UPDATE "network" AS n
SET "owner_gateway_id" = g."id",
    "sink_long_rd_id" = g."long_rd_id",
    "long_rd_first" = g."long_rd_block" * 256,
    "long_rd_last" = g."long_rd_block" * 256 + 255
FROM (
  SELECT "id", "long_rd_id", "long_rd_block" FROM "gateways"
  WHERE "revoked_at" IS NULL AND "long_rd_id" IS NOT NULL
  ORDER BY "long_rd_id" LIMIT 1
) AS g
WHERE n."singleton" = 1 AND n."network_id" IS NOT NULL;
