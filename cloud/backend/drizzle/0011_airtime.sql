-- Plan 01 4.7 (doc/architecture.md "Airtime rules"): the airtime policies a
-- gateway reports in its gw/status (AirtimePolicyReport[]).
ALTER TABLE "gateways" ADD COLUMN "airtime_policies" jsonb;