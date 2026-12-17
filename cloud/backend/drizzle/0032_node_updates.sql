CREATE TABLE "node_updates" (
	"device_id" uuid PRIMARY KEY NOT NULL,
	"process_id" integer NOT NULL,
	"image_id" integer NOT NULL,
	"state" text NOT NULL,
	"percent" smallint DEFAULT 0 NOT NULL,
	"for_this_node" boolean NOT NULL,
	"reason" text,
	"at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
ALTER TABLE "node_updates" ADD CONSTRAINT "node_updates_device_id_devices_id_fk" FOREIGN KEY ("device_id") REFERENCES "public"."devices"("id") ON DELETE cascade ON UPDATE no action;