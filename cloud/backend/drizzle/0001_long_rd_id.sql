-- OpenNR+ names for the network parameters (plan 01, task 3.2): the `_001`
-- generation's 802.15.4 names go. Data is kept: the values already are the
-- Network ID, the MAC security keys and the Long RD IDs.
ALTER TABLE "network" RENAME COLUMN "fleet_id" TO "network_id";--> statement-breakpoint
ALTER TABLE "network" RENAME COLUMN "fleet_k1_key" TO "mac_integrity_key";--> statement-breakpoint
ALTER TABLE "network" RENAME COLUMN "fleet_k2_key" TO "mac_cipher_key";--> statement-breakpoint
ALTER TABLE "network" DROP COLUMN "fleet_pan";--> statement-breakpoint
ALTER TABLE "network" RENAME COLUMN "next_short_addr" TO "next_long_rd_id";--> statement-breakpoint
ALTER TABLE "network" RENAME CONSTRAINT "network_next_short_addr_range" TO "network_next_long_rd_id_range";--> statement-breakpoint
ALTER TABLE "gateways" RENAME COLUMN "short_addr" TO "long_rd_id";--> statement-breakpoint
ALTER TABLE "gateways" RENAME CONSTRAINT "gateways_short_addr_range" TO "gateways_long_rd_id_range";--> statement-breakpoint
ALTER INDEX "gateways_short_addr" RENAME TO "gateways_long_rd_id";--> statement-breakpoint
ALTER TABLE "node_registry" RENAME COLUMN "short_addr" TO "long_rd_id";--> statement-breakpoint
ALTER TABLE "node_registry" RENAME CONSTRAINT "node_registry_short_addr_range" TO "node_registry_long_rd_id_range";--> statement-breakpoint
ALTER INDEX "node_registry_short_addr" RENAME TO "node_registry_long_rd_id";--> statement-breakpoint
ALTER TABLE "node_mgmt_commands" RENAME COLUMN "short_addr" TO "long_rd_id";
