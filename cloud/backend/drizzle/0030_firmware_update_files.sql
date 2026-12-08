ALTER TABLE "firmware_images" ADD COLUMN "image_length" integer NOT NULL;--> statement-breakpoint
ALTER TABLE "firmware_images" ADD COLUMN "image_id" integer NOT NULL;--> statement-breakpoint
ALTER TABLE "firmware_images" ADD COLUMN "vendor" text NOT NULL;