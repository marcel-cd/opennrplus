-- Plan 01 4.5f (rule Q1): the nodes' events' outbox. An event carries its
-- ring's name and its number in it; the node repeats it until the backend
-- confirmed it, so the unique index takes each once (rows without the
-- numbers, NULL, never meet). The sensor report says how many events wait
-- and how many a full ring dropped.
ALTER TABLE "node_events" ADD COLUMN "outbox_epoch" bigint;--> statement-breakpoint
ALTER TABLE "node_events" ADD COLUMN "outbox_seq" integer;--> statement-breakpoint
ALTER TABLE "sensor_readings" ADD COLUMN "outbox_pending" integer;--> statement-breakpoint
ALTER TABLE "sensor_readings" ADD COLUMN "outbox_lost" integer;--> statement-breakpoint
CREATE UNIQUE INDEX "node_events_outbox_once" ON "node_events" USING btree ("device_id","outbox_epoch","outbox_seq");