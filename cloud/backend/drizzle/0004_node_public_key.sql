-- The node's own P-256 public key (doc/architecture.md K1): the column
-- the factory key used, now the node's EDHOC credential (plan 01, 5.1).
ALTER TABLE "node_registry" RENAME COLUMN "factory_pubkey" TO "public_key";
