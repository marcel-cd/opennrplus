CREATE TABLE "update_control" (
	"id" smallint PRIMARY KEY DEFAULT 1 NOT NULL,
	"firmware_id" uuid,
	"process_id" integer DEFAULT 0 NOT NULL,
	"action" smallint DEFAULT 0 NOT NULL,
	"delay_unit" smallint DEFAULT 0 NOT NULL,
	"delay" smallint DEFAULT 0 NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
ALTER TABLE "update_control" ADD CONSTRAINT "update_control_firmware_id_firmware_images_id_fk" FOREIGN KEY ("firmware_id") REFERENCES "public"."firmware_images"("id") ON DELETE set null ON UPDATE no action;