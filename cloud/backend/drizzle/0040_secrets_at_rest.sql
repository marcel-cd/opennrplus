-- The cloud's secrets are encrypted at rest (doc/gateway/network-owner.org,
-- "The cloud"): the network row's MAC key pairs and join key, each node's
-- join record (AES-256-GCM, each value version | nonce | ciphertext | tag,
-- with SECRETS_KEY from the cloud's environment). 0: the row's secrets as
-- written before, plain; the backend encrypts them once at its start and
-- sets 1. No CHECK holds the columns' lengths, so the longer values fit.
ALTER TABLE "network" ADD COLUMN "secrets_version" smallint DEFAULT 0 NOT NULL;--> statement-breakpoint
ALTER TABLE "node_registry" ADD COLUMN "secrets_version" smallint DEFAULT 0 NOT NULL;
