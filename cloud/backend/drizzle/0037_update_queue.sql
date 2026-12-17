-- One update for several hardware models: the files still to come, one
-- after the other (firmware ids, in order), and whether the backend installs
-- each of them by itself once every node of its model has it.
ALTER TABLE "update_control" ADD COLUMN "queue" jsonb DEFAULT '[]'::jsonb NOT NULL;--> statement-breakpoint
ALTER TABLE "update_control" ADD COLUMN "auto_install" boolean DEFAULT false NOT NULL;