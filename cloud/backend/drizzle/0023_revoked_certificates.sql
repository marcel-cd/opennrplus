CREATE TABLE "revoked_certificates" (
	"serial" text PRIMARY KEY NOT NULL,
	"gateway_code" text NOT NULL,
	"reason" text NOT NULL,
	"revoked_at" timestamp with time zone DEFAULT now() NOT NULL,
	"expires_at" timestamp with time zone NOT NULL
);
