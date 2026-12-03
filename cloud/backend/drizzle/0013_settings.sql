ALTER TABLE "network" ALTER COLUMN "channel" DROP DEFAULT;--> statement-breakpoint
ALTER TABLE "network" ALTER COLUMN "channel" DROP NOT NULL;--> statement-breakpoint
ALTER TABLE "network" ALTER COLUMN "report_interval_s" DROP DEFAULT;--> statement-breakpoint
ALTER TABLE "network" ALTER COLUMN "report_interval_s" DROP NOT NULL;--> statement-breakpoint
ALTER TABLE "gateways" ADD COLUMN "settings" jsonb;--> statement-breakpoint
ALTER TABLE "gateways" ADD COLUMN "settings_at" timestamp with time zone;--> statement-breakpoint
-- Plan 4.10b: the old defaults are the settings file's now (NULL), the
-- cloud keeps no copy of them.
UPDATE "network" SET "channel" = NULL WHERE "channel" = 0;--> statement-breakpoint
UPDATE "network" SET "report_interval_s" = NULL WHERE "report_interval_s" = 60;
