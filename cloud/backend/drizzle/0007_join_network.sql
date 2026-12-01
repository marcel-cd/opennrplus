-- The network from the cloud for the join servers (plan 3.4c): the network's
-- join key, and each gateway's block of Long RD IDs for the nodes it admits.
ALTER TABLE "gateways" ADD COLUMN "long_rd_block" integer;--> statement-breakpoint
ALTER TABLE "network" ADD COLUMN "join_key" "bytea";--> statement-breakpoint
CREATE UNIQUE INDEX "gateways_long_rd_block" ON "gateways" USING btree ("long_rd_block") WHERE "gateways"."long_rd_block" IS NOT NULL;--> statement-breakpoint
ALTER TABLE "gateways" ADD CONSTRAINT "gateways_long_rd_block_range" CHECK ("gateways"."long_rd_block" BETWEEN 1 AND 239);