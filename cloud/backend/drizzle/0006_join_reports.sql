-- The gateways report their join servers' decisions (plan 3.4b): the join log
-- of every gateway, and on each node how, where and when it was admitted.
CREATE TABLE "join_log" (
	"gateway_id" uuid NOT NULL,
	"seq" bigint NOT NULL,
	"t" bigint NOT NULL,
	"event" text NOT NULL,
	"eui64" "bytea",
	"detail" integer DEFAULT 0 NOT NULL,
	"reason" text,
	"received_at" timestamp with time zone DEFAULT now() NOT NULL,
	CONSTRAINT "join_log_gateway_id_seq_pk" PRIMARY KEY("gateway_id","seq")
);
--> statement-breakpoint
ALTER TABLE "node_registry" ADD COLUMN "admitted_how" text;--> statement-breakpoint
ALTER TABLE "node_registry" ADD COLUMN "admitted_by_gateway_id" uuid;--> statement-breakpoint
ALTER TABLE "node_registry" ADD COLUMN "admitted_at" timestamp with time zone;--> statement-breakpoint
ALTER TABLE "join_log" ADD CONSTRAINT "join_log_gateway_id_gateways_id_fk" FOREIGN KEY ("gateway_id") REFERENCES "public"."gateways"("id") ON DELETE cascade ON UPDATE no action;--> statement-breakpoint
CREATE INDEX "join_log_by_received" ON "join_log" USING btree ("received_at");--> statement-breakpoint
CREATE INDEX "join_log_by_eui64" ON "join_log" USING btree ("eui64");--> statement-breakpoint
ALTER TABLE "node_registry" ADD CONSTRAINT "node_registry_admitted_by_gateway_id_gateways_id_fk" FOREIGN KEY ("admitted_by_gateway_id") REFERENCES "public"."gateways"("id") ON DELETE set null ON UPDATE no action;