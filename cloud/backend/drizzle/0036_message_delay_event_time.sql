-- A node's message: how long it was on its way to the gateway's radio
-- (GatewayDeviceFrame.mesh_delay_ms), beside the hops of a status report,
-- and both for the node's last message on its device. An event whose node
-- gave no age (it restarted before sending it): its time is the arrival's,
-- and time_known says so.
ALTER TABLE "device_telemetry" ADD COLUMN "delay_ms" integer;--> statement-breakpoint
ALTER TABLE "devices" ADD COLUMN "last_hop_count" integer;--> statement-breakpoint
ALTER TABLE "devices" ADD COLUMN "last_delay_ms" integer;--> statement-breakpoint
ALTER TABLE "node_events" ADD COLUMN "time_known" boolean DEFAULT true NOT NULL;