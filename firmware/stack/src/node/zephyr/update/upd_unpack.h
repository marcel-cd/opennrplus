// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Taking an update file into use, its platform-free part (rule O1;
 * doc/node/update.org, "The update file"; doc/stack/update.org, "On a
 * Zephyr node"): the file's headers read and checked, then the image
 * decrypted (AES-128-GCM, the header in clear as additional data),
 * unpacked (LZMA2, NCS nrf_compress) and written into MCUboot's second
 * slot, in one pass over the store. Ports: the store (upd_src), the slot
 * (upd_slot), the crypto (upd_crypt.h). Run by node_upd_take.c on the
 * node, by tests/update on the PC.
 *
 * The LZMA2 dictionary is the slot itself (nrf_compress's external
 * dictionary, upd_dict.c): what the decoder wrote is read back from
 * there, only its last 1 KB is in RAM (impl.: 8 KB less RAM).
 */

#ifndef UPD_UNPACK_H_
#define UPD_UNPACK_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/ota_msg.h>

#include "upd_crypt.h"

/* The OTA file, from offset 0 (the node's store): read returns len, or
 * < 0. */
struct upd_src {
	int (*read)(void *ctx, uint32_t off, uint8_t *buf, size_t len);
	void *ctx;
};

/* MCUboot's second slot: written in order from offset 0, each octet
 * once; read back anywhere it was written. 0 or < 0. */
struct upd_slot {
	int (*write)(void *ctx, const uint8_t *data, size_t len);
	int (*read)(void *ctx, uint32_t off, uint8_t *buf, size_t len);
	void *ctx;
};

/* A file's headers: the OTA file header (TS 103 874-4 4.2) and the
 * header in clear of the software image file (impl.). */
struct upd_head {
	struct onrp_ota_file_hdr ota;
	uint16_t ota_len;
	struct onrp_ota_clear_hdr clear;
	uint8_t clear_raw[ONRP_OTA_CLEAR_LEN]; /* the GCM's additional data */
};

/* The headers of the file of `total` octets in src, checked: an OTA file
 * header with a UUID whose Length matches total (4.2), format 1, the
 * model `model`, an image of at most `max` octets. 0, or -EBADMSG not
 * such a file, -ENOTSUP another format, -ENODEV another model, -EFBIG
 * the image does not fit, or the store's error. */
int upd_head_read(const struct upd_src *src, uint32_t total, uint8_t model, uint32_t max,
		  struct upd_head *h);

/* The image into slot: 0 when the tag verified, the image is as long as
 * the header says, starts with MCUboot's header of the same version, and
 * the SHA-256 of its header, body and protected TLVs is the header's
 * hash. -EACCES the tag did not verify (another key, a damaged file),
 * -EILSEQ it did but the image did not unpack, -EBADMSG the image is not
 * the one the header names, or the store's or the slot's error. On an
 * error the slot holds what was written: the caller erases it. */
int upd_unpack(const struct upd_src *src, uint32_t total, const struct upd_head *h,
	       const uint8_t key[UPD_KEY_LEN], const struct upd_slot *slot);

/* The key check value (impl., onrp_ota.py's kcv()): the first 3 octets
 * of AES-128-GCM over nothing, nonce 0^96, additional data "KCV". */
#define UPD_KCV_LEN 3U
int upd_kcv(const uint8_t key[UPD_KEY_LEN], uint8_t kcv[UPD_KCV_LEN]);

/* ---- upd_dict.c: the LZMA2 dictionary on the slot (not an API) ------------------ */

/* Ready for one image: the codec instance nrf_compress's LZMA takes. */
void *upd_dict_begin(const struct upd_slot *slot, const struct onrp_ota_clear_hdr *h);
/* The first error of the slot or of the image so far (0 none). */
int upd_dict_err(void);
/* All written: 0, or -EBADMSG (length, MCUboot header, hash). */
int upd_dict_end(void);

#endif /* UPD_UNPACK_H_ */
