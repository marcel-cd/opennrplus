-- Plan 01 5.3 / 5.4 / 3.3: the demo node's sensor reports and events, and
-- the network's report interval for the nodes (C1).
CREATE TABLE "node_events" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"device_id" uuid NOT NULL,
	"gateway_id" uuid,
	"kind" text NOT NULL,
	"node_uptime_sec" integer,
	"ts" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "sensor_readings" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"device_id" uuid NOT NULL,
	"gateway_id" uuid,
	"temperature_cc" integer,
	"humidity_cpct" integer,
	"pressure_pa" integer,
	"gas_ohm" integer,
	"battery_mv" integer,
	"charging" boolean,
	"node_uptime_sec" integer,
	"ts" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "report_interval_s" integer DEFAULT 60 NOT NULL;--> statement-breakpoint
ALTER TABLE "node_events" ADD CONSTRAINT "node_events_device_id_devices_id_fk" FOREIGN KEY ("device_id") REFERENCES "public"."devices"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "node_events" ADD CONSTRAINT "node_events_gateway_id_gateways_id_fk" FOREIGN KEY ("gateway_id") REFERENCES "public"."gateways"("id") ON DELETE set null ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "sensor_readings" ADD CONSTRAINT "sensor_readings_device_id_devices_id_fk" FOREIGN KEY ("device_id") REFERENCES "public"."devices"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "sensor_readings" ADD CONSTRAINT "sensor_readings_gateway_id_gateways_id_fk" FOREIGN KEY ("gateway_id") REFERENCES "public"."gateways"("id") ON DELETE set null ON UPDATE no action;--> statement-breakpoint
CREATE INDEX "node_events_device_ts" ON "node_events" USING btree ("device_id","ts" DESC NULLS LAST);--> statement-breakpoint
CREATE INDEX "sensor_readings_device_ts" ON "sensor_readings" USING btree ("device_id","ts" DESC NULLS LAST);