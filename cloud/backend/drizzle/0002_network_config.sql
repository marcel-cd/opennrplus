-- The network configuration (rule C2, plan 2.4): its version, the operating
-- channel and the MAC configuration keys that differ from the defaults.
ALTER TABLE "network" ADD COLUMN "config_version" integer DEFAULT 1 NOT NULL;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "channel" integer DEFAULT 0 NOT NULL;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "mac_config" jsonb DEFAULT '{}'::jsonb NOT NULL;