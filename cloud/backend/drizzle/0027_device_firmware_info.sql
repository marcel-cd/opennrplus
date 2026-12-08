-- A node's firmware from its info (plan 01 7.1a): null until it reported
-- one; the old placeholder '0.0.0' meant the same.
ALTER TABLE "device_telemetry" ALTER COLUMN "firmware" DROP NOT NULL;--> statement-breakpoint
ALTER TABLE "devices" ALTER COLUMN "firmware" DROP DEFAULT;--> statement-breakpoint
ALTER TABLE "devices" ALTER COLUMN "firmware" DROP NOT NULL;--> statement-breakpoint
UPDATE "devices" SET "firmware" = NULL WHERE "firmware" IN ('0.0.0', '');--> statement-breakpoint
ALTER TABLE "devices" ADD COLUMN "firmware_build" text;
