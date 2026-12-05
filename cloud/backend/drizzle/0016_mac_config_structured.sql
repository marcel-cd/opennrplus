-- Plan 01 4.5d-3a (rule C2): settings as structures, never by name.
-- network.mac_config held "<group>.<field>" -> value and
-- "airtime.<policy>.<field>" -> value; it becomes an onrp.cfg.MacConfig as
-- JSON (proto3 JSON names): {"<group>": {"<field>": value}, "airtime":
-- [{"policy": id, "field": n, "value": v}]}. A policy's number is the
-- gateway app's (firmware/gateway/radio gw_airtime.c: default 0, battery 1,
-- router 2, listening 3), a field's onrp.cfg.AirtimeField; a key of
-- another policy or field, radio.channel (the network's own column) and
-- version are dropped.
UPDATE "network" SET "mac_config" = (
  SELECT COALESCE(jsonb_object_agg(g.grp, g.fields), '{}'::jsonb)
  FROM (
    SELECT split_part(e.key, '.', 1) AS grp,
           jsonb_object_agg(
             lower(left(replace(initcap(split_part(e.key, '.', 2)), '_', ''), 1)) ||
               substr(replace(initcap(split_part(e.key, '.', 2)), '_', ''), 2),
             e.value) AS fields
    FROM jsonb_each("network"."mac_config") e
    WHERE e.key ~ '^[a-z][a-z0-9_]*\.[a-z][a-z0-9_]*$'
      AND e.key NOT LIKE 'airtime.%'
      AND e.key <> 'radio.channel'
    GROUP BY 1
  ) g
) || (
  SELECT CASE WHEN count(*) = 0 THEN '{}'::jsonb
              ELSE jsonb_build_object('airtime', jsonb_agg(jsonb_build_object(
                'policy', a.policy, 'field', a.field, 'value', a.value)))
         END
  FROM (
    SELECT CASE split_part(e.key, '.', 2)
             WHEN 'default' THEN 0 WHEN 'battery' THEN 1
             WHEN 'router' THEN 2 WHEN 'listening' THEN 3 END AS policy,
           CASE split_part(e.key, '.', 3)
             WHEN 'repetition' THEN 1 WHEN 'listen_every' THEN 2
             WHEN 'always_listen' THEN 3 END AS field,
           e.value AS value
    FROM jsonb_each("network"."mac_config") e
    WHERE e.key LIKE 'airtime.%.%'
  ) a
  WHERE a.policy IS NOT NULL AND a.field IS NOT NULL
);--> statement-breakpoint
-- The gateways' reports named their keys: void until they report again
-- (at their next connect, after the firmware with link version 8).
UPDATE "gateways" SET "settings" = NULL, "settings_at" = NULL;
