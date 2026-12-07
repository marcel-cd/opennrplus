DROP INDEX "gateways_serial";--> statement-breakpoint
ALTER TABLE "gateways" DROP COLUMN "serial";--> statement-breakpoint
ALTER TABLE "gateways" ADD COLUMN "key_fingerprint" text;