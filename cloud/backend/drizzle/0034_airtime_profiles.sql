ALTER TABLE "gateways" RENAME COLUMN "airtime_policies" TO "airtime_profiles";--> statement-breakpoint
UPDATE "gateways" SET "settings" = replace("settings"::text, '"policy":', '"profile":')::jsonb WHERE "settings" IS NOT NULL;--> statement-breakpoint
UPDATE "network" SET "mac_config" = replace("mac_config"::text, '"policy":', '"profile":')::jsonb;
