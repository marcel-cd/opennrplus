-- The factory key is optional: the PSK join (CoJP) does not use it; it
-- returns as the node's credential with EDHOC.
ALTER TABLE "node_registry" ALTER COLUMN "factory_pubkey" DROP NOT NULL;
