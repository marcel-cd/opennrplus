CREATE TABLE "firmware_images" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"hw_model" smallint NOT NULL,
	"version" text NOT NULL,
	"size" integer NOT NULL,
	"image_hash" "bytea" NOT NULL,
	"key_hash" "bytea",
	"note" text,
	"data" "bytea" NOT NULL,
	"uploaded_at" timestamp with time zone DEFAULT now() NOT NULL,
	CONSTRAINT "firmware_images_image_hash_unique" UNIQUE("image_hash")
);
