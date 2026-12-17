// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Taking an update file into use, its platform-free part (upd_unpack.h).
 *
 * The file (TS 103 874-4 4.2; doc/node/update.org): the OTA file header
 * (24 octets with a UUID), the header in clear (58), the ciphertext, the
 * 16-octet tag. The ciphertext is read in pieces of CHUNK, decrypted and
 * given to the LZMA2 decoder (nrf_compress: first its two-octet header,
 * then the stream), whose output lands in the slot (upd_dict.c). The tag
 * comes last: when unpacking failed on the way the rest is still
 * decrypted, so a wrong key (-EACCES) is told apart from a file that does
 * not unpack (-EILSEQ).
 */

#include <errno.h>
#include <string.h>

#include <nrf_compress/implementation.h>

#include "upd_unpack.h"

#define CHUNK 256U /* a read of the store: CONFIG_NRF_COMPRESS_CHUNK_SIZE's default */

static uint8_t ct[CHUNK], pt[CHUNK];

static int read_all(const struct upd_src *src, uint32_t off, uint8_t *buf, size_t len)
{
	int r = src->read(src->ctx, off, buf, len);

	return r == (int)len ? 0 : (r < 0 ? r : -EIO);
}

int upd_head_read(const struct upd_src *src, uint32_t total, uint8_t model, uint32_t max,
		  struct upd_head *h)
{
	uint8_t buf[ONRP_OTA_FILE_HDR_UUID + ONRP_OTA_CLEAR_LEN];
	int hl, r;

	if (total < sizeof(buf) + UPD_TAG_LEN) {
		return -EBADMSG;
	}
	r = read_all(src, 0, buf, sizeof(buf));
	if (r != 0) {
		return r;
	}
	/* 4.2: Length counts the software image file; a UUID names the
	 * product (Table 4.2-2). */
	hl = onrp_ota_file_hdr_decode(buf, sizeof(buf), &h->ota);
	if (hl != (int)ONRP_OTA_FILE_HDR_UUID || h->ota.vendor_type != ONRP_OTA_VENDOR_UUID ||
	    total != (uint32_t)hl + h->ota.length) {
		return -EBADMSG;
	}
	h->ota_len = (uint16_t)hl;
	memcpy(h->clear_raw, &buf[hl], ONRP_OTA_CLEAR_LEN);
	r = onrp_ota_clear_hdr_decode(h->clear_raw, ONRP_OTA_CLEAR_LEN, &h->clear);
	if (r < 0) {
		return r == -EBADMSG ? -ENOTSUP : r; /* a format other than 1 */
	}
	if (h->clear.hw_model != model) {
		return -ENODEV;
	}
	return h->clear.image_len < 32U || h->clear.image_len > max ? -EFBIG : 0;
}

/* One decrypted piece into the decoder, all of it. */
static int feed(const struct nrf_compress_implementation *lz, void *inst, const uint8_t *in,
		size_t n, bool last)
{
	while (n > 0U) {
		uint32_t used = 0;
		uint8_t *out = NULL;
		size_t out_n = 0;
		int r = lz->decompress(inst, in, n, last, &used, &out, &out_n);

		if (upd_dict_err() != 0) {
			return upd_dict_err();
		}
		if (r != 0 || used == 0U || used > n) {
			return -EILSEQ;
		}
		in += used;
		n -= used;
	}
	return 0;
}

int upd_unpack(const struct upd_src *src, uint32_t total, const struct upd_head *h,
	       const uint8_t key[UPD_KEY_LEN], const struct upd_slot *slot)
{
	struct nrf_compress_implementation *lz =
		nrf_compress_implementation_find(NRF_COMPRESS_TYPE_LZMA);
	uint32_t at = (uint32_t)h->ota_len + ONRP_OTA_CLEAR_LEN;
	uint32_t end = total - UPD_TAG_LEN;
	uint8_t tag[UPD_TAG_LEN];
	void *inst;
	int err, uerr;

	if (lz == NULL || lz->decompress == NULL) {
		return -ENOTSUP;
	}
	if (end <= at) {
		return -EBADMSG;
	}
	err = upd_gcm_start(key, h->clear.nonce, h->clear_raw, ONRP_OTA_CLEAR_LEN);
	if (err != 0) {
		return err;
	}
	inst = upd_dict_begin(slot, &h->clear);
	/* The output limit: never more than the header's image length. */
	uerr = lz->init(inst, h->clear.image_len) != 0 ? -EILSEQ : 0;
	while (err == 0 && at < end) {
		size_t n = end - at < CHUNK ? end - at : CHUNK;

		err = read_all(src, at, ct, n);
		err = err != 0 ? err : upd_gcm_dec(ct, pt, n);
		if (err == 0 && uerr == 0) {
			uerr = feed(lz, inst, pt, n, at + n == end);
		}
		at += (uint32_t)n;
	}
	err = err != 0 ? err : read_all(src, end, tag, sizeof(tag));
	if (err != 0) {
		upd_gcm_abort();
	} else {
		err = upd_gcm_check(tag); /* -EACCES: another key, a damaged file */
	}
	(void)lz->deinit(inst);
	memset(pt, 0, sizeof(pt));
	int dict = upd_dict_end(); /* the hash ends here in every case */

	uerr = uerr != 0 ? uerr : dict;
	return err != 0 ? err : uerr;
}

int upd_kcv(const uint8_t key[UPD_KEY_LEN], uint8_t kcv[UPD_KCV_LEN])
{
	static const uint8_t nonce[UPD_NONCE_LEN];
	static const uint8_t aad[] = {'K', 'C', 'V'};
	uint8_t tag[UPD_TAG_LEN];
	int err = upd_gcm_tag_empty(key, nonce, aad, sizeof(aad), tag);

	if (err == 0) {
		memcpy(kcv, tag, UPD_KCV_LEN);
	}
	memset(tag, 0, sizeof(tag));
	return err;
}
