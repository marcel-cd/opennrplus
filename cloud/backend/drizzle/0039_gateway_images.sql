-- The gateway's own update (doc/architecture.org U1): the images the
-- operator uploaded, each gateway's radio image version from its status
-- and its last update (the last gateway_update audit row).
CREATE TABLE "gateway_images" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"version" text NOT NULL,
	"project" text NOT NULL,
	"size" integer NOT NULL,
	"sha256" "bytea" NOT NULL,
	"data" "bytea" NOT NULL,
	"uploaded_at" timestamp with time zone DEFAULT now() NOT NULL,
	CONSTRAINT "gateway_images_sha256_unique" UNIQUE("sha256")
);
--> statement-breakpoint
ALTER TABLE "gateways" ADD COLUMN "radio_firmware" text;--> statement-breakpoint
ALTER TABLE "gateways" ADD COLUMN "last_update" jsonb;
