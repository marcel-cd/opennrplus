-- Node firmware is uploaded as the update file (TS 103 874-4):
-- its image is encrypted, the signing key's hash is no longer readable.
-- Bare MCUboot images uploaded before go.
DELETE FROM "firmware_images";--> statement-breakpoint
ALTER TABLE "firmware_images" DROP COLUMN "key_hash";
