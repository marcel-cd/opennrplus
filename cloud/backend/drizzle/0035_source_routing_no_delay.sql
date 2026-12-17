ALTER TABLE "update_control" DROP COLUMN "delay_unit";--> statement-breakpoint
ALTER TABLE "update_control" DROP COLUMN "delay";--> statement-breakpoint
UPDATE "network" SET "mac_config" = jsonb_set("mac_config" #- '{mesh,srHopLimit}', '{mesh,sourceRouting}', to_jsonb(LEAST(("mac_config" #>> '{mesh,srHopLimit}')::int, 1))) WHERE "mac_config" #> '{mesh,srHopLimit}' IS NOT NULL;--> statement-breakpoint
UPDATE "gateways" SET "settings" = replace("settings"::text, '"srHopLimit":', '"sourceRouting":')::jsonb WHERE "settings"::text LIKE '%"srHopLimit":%';
