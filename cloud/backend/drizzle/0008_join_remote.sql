-- Plan 01 3.4d2: joining opened by the operator (Remote). The gateway's
-- last reported joining state, and which window a join log entry is about.
ALTER TABLE "gateways" ADD COLUMN "joining_left_sec" integer;--> statement-breakpoint
ALTER TABLE "gateways" ADD COLUMN "joining_how" text;--> statement-breakpoint
ALTER TABLE "join_log" ADD COLUMN "how" text;