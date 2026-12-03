-- Plan 01 6.3b: diagnostics live only (the user 2026-12-03, "only do
-- realtime"): the stored rounds and the timed window go.
DROP TABLE "diagnostics" CASCADE;--> statement-breakpoint
ALTER TABLE "network" DROP COLUMN "diag_until";--> statement-breakpoint
ALTER TABLE "network" DROP COLUMN "diag_started_at";