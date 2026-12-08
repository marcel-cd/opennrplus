-- Plan 01 2.9: the record of a node's join, as its gateway reports it — a
-- secret the cloud keeps for the gateways and never reads —, the code of
-- the gateway that holds it (NULL: that gateway is gone) and when the cloud
-- took it.
ALTER TABLE "node_registry" ADD COLUMN "join_record" "bytea";--> statement-breakpoint
ALTER TABLE "node_registry" ADD COLUMN "join_record_gateway" text;--> statement-breakpoint
ALTER TABLE "node_registry" ADD COLUMN "join_record_at" timestamp with time zone;