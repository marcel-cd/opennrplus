-- A gateway added with nodes of its own takes this cloud only once somebody
-- at the gateway accepted it (rule G1): how many nodes it has, until it is
-- heard for the first time. The gateways there are have been heard already.
ALTER TABLE "gateways" ADD COLUMN "waits_with_nodes" integer;--> statement-breakpoint
-- The cloud's own address and port on the connection its hello came with:
-- what its setup page shows for this cloud, to compare before accepting it.
ALTER TABLE "gateways" ADD COLUMN "cloud_address" text;--> statement-breakpoint
ALTER TABLE "gateway_requests" ADD COLUMN "cloud_address" text;
