-- Plan 01 6.2: diagnostics on command — one row per section of a device's
-- round (counters as totals, kept 7 days), and the window in the network row.
CREATE TABLE "diagnostics" (
	"id" bigserial PRIMARY KEY NOT NULL,
	"ts" timestamp with time zone NOT NULL,
	"received_at" timestamp with time zone DEFAULT now() NOT NULL,
	"gateway_id" uuid,
	"device_id" uuid,
	"source" text NOT NULL,
	"seq" integer NOT NULL,
	"section" text NOT NULL,
	"full" boolean DEFAULT true NOT NULL,
	"approx" boolean DEFAULT false NOT NULL,
	"data" jsonb DEFAULT '{}'::jsonb NOT NULL
);
--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "diag_until" timestamp with time zone;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "diag_interval_s" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "diag_started_at" timestamp with time zone;--> statement-breakpoint
ALTER TABLE "diagnostics" ADD CONSTRAINT "diagnostics_gateway_id_gateways_id_fk" FOREIGN KEY ("gateway_id") REFERENCES "public"."gateways"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "diagnostics" ADD CONSTRAINT "diagnostics_device_id_devices_id_fk" FOREIGN KEY ("device_id") REFERENCES "public"."devices"("id") ON DELETE set null ON UPDATE no action;--> statement-breakpoint
CREATE INDEX "diagnostics_received" ON "diagnostics" USING btree ("received_at");--> statement-breakpoint
CREATE INDEX "diagnostics_device_received" ON "diagnostics" USING btree ("device_id","received_at" DESC NULLS LAST);