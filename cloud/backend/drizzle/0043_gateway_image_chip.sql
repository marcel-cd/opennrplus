-- The chip a gateway image is for, from its ESP-IDF image header
-- (esp_image_header_t.chip_id, little endian at offset 12): the cloud sends
-- a gateway only an image for its own host chip (gatewayImageMismatch(),
-- shared). The images kept so far have theirs in their bytes.
ALTER TABLE "gateway_images" ADD COLUMN "chip_id" integer;--> statement-breakpoint
UPDATE "gateway_images" SET "chip_id" = get_byte("data", 12) + 256 * get_byte("data", 13);--> statement-breakpoint
ALTER TABLE "gateway_images" ALTER COLUMN "chip_id" SET NOT NULL;
