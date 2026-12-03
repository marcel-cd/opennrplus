-- Plan 01 6.3b: diagnostics On / Off; diag_interval_s is now the
-- operator's interval (NULL: the settings file's), so the old window's goes.
ALTER TABLE "network" ADD COLUMN "diag_on" boolean DEFAULT false NOT NULL;--> statement-breakpoint
UPDATE "network" SET "diag_interval_s" = NULL;
