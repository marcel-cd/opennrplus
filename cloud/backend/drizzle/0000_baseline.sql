-- SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
-- SPDX-License-Identifier: Apache-2.0
-- Baseline of the OpenNR+ cloud schema (generated
-- by drizzle-kit, then hand-edited: the network singleton row at the end).
CREATE TYPE "public"."node_mgmt_status" AS ENUM('pending', 'acked', 'rejected');--> statement-breakpoint
CREATE TYPE "public"."node_claim_state" AS ENUM('unclaimed', 'pending_admin', 'committed', 'blocked');--> statement-breakpoint
CREATE TABLE "accounts" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"user_id" uuid NOT NULL,
	"account_id" text NOT NULL,
	"provider_id" text NOT NULL,
	"access_token" text,
	"refresh_token" text,
	"id_token" text,
	"access_token_expires_at" timestamp with time zone,
	"refresh_token_expires_at" timestamp with time zone,
	"scope" text,
	"password" text,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "sessions" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"user_id" uuid NOT NULL,
	"token" text NOT NULL,
	"expires_at" timestamp with time zone NOT NULL,
	"ip_address" text,
	"user_agent" text,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL,
	CONSTRAINT "sessions_token_unique" UNIQUE("token")
);
--> statement-breakpoint
CREATE TABLE "users" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"email" text NOT NULL,
	"email_verified" boolean DEFAULT false NOT NULL,
	"name" text NOT NULL,
	"image" text,
	"locale" text DEFAULT 'de-DE' NOT NULL,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "verifications" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"identifier" text NOT NULL,
	"value" text NOT NULL,
	"expires_at" timestamp with time zone NOT NULL,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "device_telemetry" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"device_id" uuid NOT NULL,
	"gateway_id" uuid,
	"battery" integer NOT NULL,
	"signal" integer NOT NULL,
	"firmware" text NOT NULL,
	"mesh_depth" integer,
	"tx_power_to_parent_dbm" integer,
	"parent_path_loss_db" integer,
	"ack_broadcast_tx_power_dbm" integer,
	"rssi_dbm" integer,
	"lqi" integer,
	"hop_count" integer,
	"parent_eui64" text,
	"ts" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "devices" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"code" text NOT NULL,
	"name" text,
	"battery" integer DEFAULT 0 NOT NULL,
	"signal" integer DEFAULT 0 NOT NULL,
	"firmware" text DEFAULT '0.0.0' NOT NULL,
	"hw_model" smallint,
	"last_seen_at" timestamp with time zone,
	"reported_at" timestamp with time zone,
	"tx_power_to_parent_dbm" integer,
	"parent_path_loss_db" integer,
	"ack_broadcast_tx_power_dbm" integer,
	"released_at" timestamp with time zone,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "gateway_audit" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"gateway_id" uuid,
	"event" text NOT NULL,
	"ip" text,
	"cert_fp" text,
	"detail" jsonb DEFAULT '{}'::jsonb NOT NULL,
	"ts" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "gateway_registry" (
	"serial" text PRIMARY KEY NOT NULL,
	"claim_token_hash" text NOT NULL,
	"manufactured_at" timestamp with time zone DEFAULT now() NOT NULL,
	"hardware_rev" text,
	"hw_model" smallint,
	"batch_id" text,
	"notes" text,
	"disabled_at" timestamp with time zone,
	"disabled_reason" text,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL
);
--> statement-breakpoint
CREATE TABLE "gateways" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"code" text NOT NULL,
	"name" text,
	"description" text,
	"color" text DEFAULT '#1d6fb5' NOT NULL,
	"last_seen_at" timestamp with time zone,
	"reported_at" timestamp with time zone,
	"firmware" text,
	"hw_model" smallint,
	"reported_hw_model" smallint,
	"uptime_sec" integer,
	"node_count" integer,
	"mesh_depth" integer,
	"region" text,
	"sort_order" integer DEFAULT 0 NOT NULL,
	"short_addr" integer,
	"serial" text,
	"status" text DEFAULT 'claimed' NOT NULL,
	"claimed_at" timestamp with time zone,
	"enrolled_at" timestamp with time zone,
	"revoked_at" timestamp with time zone,
	"cert_serial" text,
	"cert_pem" text,
	"cert_fingerprint" text,
	"cert_expires_at" timestamp with time zone,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL,
	CONSTRAINT "gateways_short_addr_range" CHECK ("gateways"."short_addr" BETWEEN 1 AND 61439)
);
--> statement-breakpoint
CREATE TABLE "network" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"singleton" integer DEFAULT 1 NOT NULL,
	"fleet_id" bigint,
	"fleet_pan" integer,
	"fleet_k1_key" "bytea",
	"fleet_k2_key" "bytea",
	"next_short_addr" integer DEFAULT 1 NOT NULL,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL,
	CONSTRAINT "network_singleton_unique" UNIQUE("singleton"),
	CONSTRAINT "network_singleton" CHECK ("network"."singleton" = 1),
	CONSTRAINT "network_next_short_addr_range" CHECK ("network"."next_short_addr" BETWEEN 1 AND 61440)
);
--> statement-breakpoint
CREATE TABLE "node_mgmt_commands" (
	"id" uuid PRIMARY KEY DEFAULT gen_random_uuid() NOT NULL,
	"serial" text NOT NULL,
	"type" smallint NOT NULL,
	"reason" text,
	"short_addr" integer,
	"status" "node_mgmt_status" DEFAULT 'pending' NOT NULL,
	"attempts" integer DEFAULT 0 NOT NULL,
	"result_code" smallint,
	"created_by_user_id" uuid,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"last_sent_at" timestamp with time zone,
	"completed_at" timestamp with time zone
);
--> statement-breakpoint
CREATE TABLE "node_registry" (
	"serial" text PRIMARY KEY NOT NULL,
	"eui64" "bytea" NOT NULL,
	"hw_model" smallint,
	"factory_pubkey" "bytea" NOT NULL,
	"psk_jrc" "bytea",
	"oscore_replay_high_water" bigint DEFAULT 0 NOT NULL,
	"oscore_replay_bitmap" "bytea" DEFAULT '\x0000000000000000'::bytea NOT NULL,
	"cloud_oscore_ssn" bigint DEFAULT 0 NOT NULL,
	"claim_state" "node_claim_state" DEFAULT 'unclaimed' NOT NULL,
	"claim_state_changed_at" timestamp with time zone DEFAULT now() NOT NULL,
	"admin_approved" boolean DEFAULT false NOT NULL,
	"blocked_reason" text,
	"short_addr" integer,
	"created_at" timestamp with time zone DEFAULT now() NOT NULL,
	"updated_at" timestamp with time zone DEFAULT now() NOT NULL,
	CONSTRAINT "node_registry_short_addr_range" CHECK ("node_registry"."short_addr" BETWEEN 1 AND 61439),
	CONSTRAINT "node_registry_hw_model_range" CHECK ("node_registry"."hw_model" BETWEEN 0 AND 255)
);
--> statement-breakpoint
ALTER TABLE "accounts" ADD CONSTRAINT "accounts_user_id_users_id_fk" FOREIGN KEY ("user_id") REFERENCES "public"."users"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "sessions" ADD CONSTRAINT "sessions_user_id_users_id_fk" FOREIGN KEY ("user_id") REFERENCES "public"."users"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "device_telemetry" ADD CONSTRAINT "device_telemetry_device_id_devices_id_fk" FOREIGN KEY ("device_id") REFERENCES "public"."devices"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "device_telemetry" ADD CONSTRAINT "device_telemetry_gateway_id_gateways_id_fk" FOREIGN KEY ("gateway_id") REFERENCES "public"."gateways"("id") ON DELETE set null ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "gateway_audit" ADD CONSTRAINT "gateway_audit_gateway_id_gateways_id_fk" FOREIGN KEY ("gateway_id") REFERENCES "public"."gateways"("id") ON DELETE set null ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "node_mgmt_commands" ADD CONSTRAINT "node_mgmt_commands_serial_node_registry_serial_fk" FOREIGN KEY ("serial") REFERENCES "public"."node_registry"("serial") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
ALTER TABLE "node_mgmt_commands" ADD CONSTRAINT "node_mgmt_commands_created_by_user_id_users_id_fk" FOREIGN KEY ("created_by_user_id") REFERENCES "public"."users"("id") ON DELETE set null ON UPDATE no action;--> statement-breakpoint
CREATE UNIQUE INDEX "users_email_unique" ON "users" USING btree ("email");--> statement-breakpoint
CREATE INDEX "device_telemetry_device_ts" ON "device_telemetry" USING btree ("device_id","ts" DESC NULLS LAST);--> statement-breakpoint
CREATE INDEX "device_telemetry_ts" ON "device_telemetry" USING btree ("ts" DESC NULLS LAST);--> statement-breakpoint
CREATE UNIQUE INDEX "devices_code" ON "devices" USING btree ("code");--> statement-breakpoint
CREATE INDEX "gateway_audit_by_gateway" ON "gateway_audit" USING btree ("gateway_id","ts");--> statement-breakpoint
CREATE INDEX "gateway_audit_by_ts" ON "gateway_audit" USING btree ("ts");--> statement-breakpoint
CREATE INDEX "gateway_registry_disabled" ON "gateway_registry" USING btree ("disabled_at");--> statement-breakpoint
CREATE UNIQUE INDEX "gateways_code" ON "gateways" USING btree ("code");--> statement-breakpoint
CREATE UNIQUE INDEX "gateways_serial" ON "gateways" USING btree ("serial") WHERE "gateways"."serial" IS NOT NULL;--> statement-breakpoint
CREATE UNIQUE INDEX "gateways_short_addr" ON "gateways" USING btree ("short_addr") WHERE "gateways"."short_addr" IS NOT NULL;--> statement-breakpoint
CREATE UNIQUE INDEX "node_mgmt_one_pending" ON "node_mgmt_commands" USING btree ("serial") WHERE "node_mgmt_commands"."status" = 'pending';--> statement-breakpoint
CREATE UNIQUE INDEX "node_registry_eui64_unique" ON "node_registry" USING btree ("eui64");--> statement-breakpoint
CREATE INDEX "node_registry_state" ON "node_registry" USING btree ("claim_state");--> statement-breakpoint
CREATE INDEX "node_registry_hw_model" ON "node_registry" USING btree ("hw_model");--> statement-breakpoint
CREATE UNIQUE INDEX "node_registry_short_addr" ON "node_registry" USING btree ("short_addr") WHERE "node_registry"."short_addr" IS NOT NULL;--> statement-breakpoint
-- The one network; its keys are allocated on the first gateway enrol.
INSERT INTO "network" DEFAULT VALUES;
