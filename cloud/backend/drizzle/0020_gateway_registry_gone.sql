ALTER TABLE "gateway_registry" DISABLE ROW LEVEL SECURITY;--> statement-breakpoint
DROP TABLE "gateway_registry" CASCADE;--> statement-breakpoint
ALTER TABLE "gateways" ALTER COLUMN "status" SET DEFAULT 'active';