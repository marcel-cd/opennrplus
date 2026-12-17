-- (doc/architecture.md "Airtime rules") The airtime policies a
-- gateway reports in its gw/status (AirtimePolicyReport[]).
ALTER TABLE "gateways" ADD COLUMN "airtime_policies" jsonb;