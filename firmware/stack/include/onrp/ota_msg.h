// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ software update — the formats of TS 103 874-4 V2.1.1 (rule O1;
 * doc/stack/update.org): the management application's messages (clause
 * 6, endpoint 0x8007), the OTA Control Element (Annex A, a CDD data item
 * on the same endpoint), the OTA file header (4.2) and the header in
 * clear of OpenNR+'s software image file (impl., doc/node/update.org).
 * Plain C, no state. Big-endian, the first octet first (4.4).
 *
 * Encoders return the octets written or -ENOBUFS / -EINVAL; decoders 0
 * (the file headers: the octets they take), -EMSGSIZE too short,
 * -EBADMSG a value they cannot take (an unknown message, a reserved
 * code).
 */

#ifndef ONRP_OTA_MSG_H_
#define ONRP_OTA_MSG_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Messages (clause 6) ------------------------------------------------------------ */

enum onrp_ota_msg_id {
	ONRP_OTA_MSG_AVAILABLE = 0, /* Software Image Available (6.2), FT -> PT */
	ONRP_OTA_MSG_START = 1,     /* Start Transfer (6.3), PT -> FT */
	ONRP_OTA_MSG_FIRST = 2,     /* First Block Transfer (6.4), FT -> PT */
	ONRP_OTA_MSG_FAILURE = 3,   /* Block Transfer Failure (6.5), either */
	ONRP_OTA_MSG_REQUEST = 4,   /* Block Request (6.6), PT -> FT */
	ONRP_OTA_MSG_BLOCK = 5,     /* Block Transfer (6.7), FT -> PT */
	ONRP_OTA_MSG_COMPLETED = 6, /* Block Transfer Completed (6.8), PT -> FT */
};

/* "Version: provides the version of the message" — the clause gives no
 * value; 0 as the OTA file header's version (4.2) (impl.). Received: any. */
#define ONRP_OTA_MSG_VERSION 0U

/* Error cause (Table 6.5-2). */
enum onrp_ota_cause {
	ONRP_OTA_CAUSE_HIGH_LOAD = 0, /* FT side high load detected */
	ONRP_OTA_CAUSE_GENERAL = 1,   /* General error; process is aborted */
};

/* Octets in front of the data block: First Block Transfer 9, Block
 * Transfer 9. */
#define ONRP_OTA_FIRST_HDR 9U
#define ONRP_OTA_BLOCK_HDR 9U
#define ONRP_OTA_MSG_MAX_HDR 9U

struct onrp_ota_msg {
	uint8_t id;          /* enum onrp_ota_msg_id */
	uint8_t version;
	uint8_t process;     /* OTA Process ID */
	uint16_t image;      /* OTA Software Image ID (all but 6.2, 6.8) */
	uint32_t length;     /* First Block Transfer: Length */
	uint32_t offset;     /* Block Request, Block Transfer */
	uint8_t cause;       /* Block Transfer Failure */
	const uint8_t *data; /* First Block / Block Transfer: the data block */
	size_t data_len;
};

int onrp_ota_msg_encode(const struct onrp_ota_msg *m, uint8_t *buf, size_t cap);
/* m->data points into buf. */
int onrp_ota_msg_decode(const uint8_t *buf, size_t len, struct onrp_ota_msg *m);

/* ---- OTA Control Element (Annex A.2) ------------------------------------------------ */

/** @name Software update */

/** What the nodes do with the update file: `action` of `struct onrp_ota_ctl`. */
enum onrp_ota_action {
	/** Nothing: no node fetches the file, passes it on or takes it into use. Stops an update. */
	ONRP_OTA_ACTION_NONE = 0,
	/**
	 * A node fetches the file from its parent and keeps it: every node
	 * that may route, to pass it on to its children, and every node the
	 * file is for (its product's UUID and hardware model, another version
	 * than it runs).
	 */
	ONRP_OTA_ACTION_DISTRIBUTE = 1,
	/** As 1, and a node the file is for takes it into use as soon as it has it whole. */
	ONRP_OTA_ACTION_USE = 2,
};

#define ONRP_OTA_CTL_LEN    10U   /* without extensions */
#define ONRP_OTA_CTL_MAX    12U   /* with the EndPoint extension */
#define ONRP_OTA_EXT_EP     0x80U /* OTA Extensions bit 0 (Table A.2-2; bit 0 the MSB, 4.4) */

/**
 * The software update's control, as `onrp_sink_update_control()` takes
 * it: which update file, and what the nodes do with it. The file's ID and
 * the image's length are those in the update file's header; a node checks
 * the file it fetched against them and takes no other.
 */
struct onrp_ota_ctl {
	/**
	 * The number of this update, 0 to 255, the backend's choice. A control
	 * with another number is a new update: what ran ends.
	 */
	uint8_t process_id;
	uint16_t image_id;   /**< The file's ID, as in the update file's header. */
	/** The image's length in bytes: the update file without its header of 24 bytes. */
	uint32_t image_len;
	uint8_t action;      /**< What to do: an `enum onrp_ota_action`. Over 2: `-EINVAL`. */
	bool has_endpoint;   /**< Leave false: OpenNR+'s nodes do not use it. */
	uint16_t endpoint;   /**< Only read when `has_endpoint` is true. */
};

int onrp_ota_ctl_encode(const struct onrp_ota_ctl *c, uint8_t *buf, size_t cap);
/* The first element of a data item; *used its octets (A.1: the next one
 * can be found; extensions not known are not, so they end the item). */
int onrp_ota_ctl_decode(const uint8_t *buf, size_t len, struct onrp_ota_ctl *c, size_t *used);

/* ---- The OTA file (4.2) and the image file's header in clear (impl.) ---------------- */

/* Vendor ID type (Table 4.2-2). */
enum onrp_ota_vendor_type {
	ONRP_OTA_VENDOR_EP = 0x01,     /* an EndPoint value, 2 octets */
	ONRP_OTA_VENDOR_UUID = 0x02,   /* RFC 4122 UUID, 16 octets */
	ONRP_OTA_VENDOR_EUI64 = 0x03,  /* 8 octets */
};

#define ONRP_OTA_FILE_HDR_MIN  8U   /* Version, Length, Image ID, Vendor ID type */
#define ONRP_OTA_FILE_HDR_UUID 24U  /* ... and a UUID */
#define ONRP_OTA_VENDOR_MAX    16U

struct onrp_ota_file_hdr {
	uint8_t version;     /* 0 (4.2) */
	uint32_t length;     /* octets of the software image file that follows */
	uint16_t image;      /* OTA Software Image ID: CRC-16 of that file */
	uint8_t vendor_type; /* enum onrp_ota_vendor_type */
	uint8_t vendor_len;
	uint8_t vendor[ONRP_OTA_VENDOR_MAX];
};

/* The header's length from its first octets (the Vendor ID type at
 * octet 7): > 0, or -EMSGSIZE fewer than 8, -EBADMSG a reserved type. */
int onrp_ota_file_hdr_len(const uint8_t *buf, size_t len);
int onrp_ota_file_hdr_encode(const struct onrp_ota_file_hdr *h, uint8_t *buf, size_t cap);
int onrp_ota_file_hdr_decode(const uint8_t *buf, size_t len, struct onrp_ota_file_hdr *h);

/* The software image file of OpenNR+ starts with a header in clear
 * (impl., doc/node/update.org "The update file"): Format (1, = 1),
 * hardware model (1), MCUboot version (major, minor, revision (2), build
 * (4)), image length (4), image hash (32), nonce (12); the encrypted
 * image and its tag follow. */
#define ONRP_OTA_CLEAR_FORMAT 1U
#define ONRP_OTA_CLEAR_LEN    58U

struct onrp_ota_clear_hdr {
	uint8_t format;
	uint8_t hw_model;
	uint8_t major, minor;
	uint16_t revision;
	uint32_t build;
	uint32_t image_len;
	uint8_t hash[32];
	uint8_t nonce[12];
};

int onrp_ota_clear_hdr_encode(const struct onrp_ota_clear_hdr *h, uint8_t *buf, size_t cap);
int onrp_ota_clear_hdr_decode(const uint8_t *buf, size_t len, struct onrp_ota_clear_hdr *h);

/* OTA Software Image ID (4.2): the CRC of TS 103 636-3 6.1.2 with 16
 * parity bits — generator x^16 + x^12 + x^5 + 1, no initial value, the
 * bits in transmission order (CRC-16/XMODEM: 0x31C3 for "123456789").
 * Chained: crc from the previous call, 0 to start. */
uint16_t onrp_ota_crc16(uint16_t crc, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_OTA_MSG_H_ */
