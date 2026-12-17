-- A board replaced by a new one (rule G1, doc/gateway/network-owner.org):
-- its request is 'replaced' and keeps the Network ID the new board took. A
-- hello from the old board that still names that network is answered
-- REPLACED with a proof signed by the issuing CA; the board drops the
-- network and says hello again with one of its own. NULL in every other
-- state.
ALTER TABLE "gateway_requests" ADD COLUMN "replaced_network_id" bigint;
