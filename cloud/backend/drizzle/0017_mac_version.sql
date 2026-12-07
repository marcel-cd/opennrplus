-- Plan 01 4.5d-3c: the MacConfig's own version, counted up only when the
-- operator changes the MAC settings or the airtime, so a key phase or a
-- channel change sends no settings to every node. It starts at the
-- NetworkConfig's version: the nodes hold that one, and never a lower one
-- must look new to them.
ALTER TABLE "network" ADD COLUMN "mac_version" integer DEFAULT 1 NOT NULL;--> statement-breakpoint
UPDATE "network" SET "mac_version" = "config_version";
