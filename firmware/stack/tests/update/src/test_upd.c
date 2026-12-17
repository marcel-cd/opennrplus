// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Taking an update file into use, the platform-free part (upd_unpack.h;
 * doc/stack/update.org, "On a Zephyr node"): a file packed by the node's
 * tool (onrp_ota.py, gen_vector.py, a test key) read from RAM as from the
 * store, decrypted, unpacked by nrf_compress's LZMA2 with its dictionary
 * on the slot, written into a RAM slot that takes each octet once and in
 * order; files sealed right whose image is not the named one or does not
 * unpack, a wrong key, damaged files. The key check value against the
 * tool's.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "upd_unpack.h"
#include "vector.h"

static const uint8_t file[] = {
#include "file.inc"
};
static const uint8_t bad[] = {
#include "bad.inc"
};
static const uint8_t junk[] = {
#include "junk.inc"
};
static const uint8_t image[] = {
#include "image.inc"
};
static const uint8_t key[UPD_KEY_LEN] = VEC_KEY;

/* ---- The store and the slot, in RAM ------------------------------------------------- */

#define MAX2(a, b) ((a) > (b) ? (a) : (b))
static uint8_t src_mem[MAX2(sizeof(file), MAX2(sizeof(bad), sizeof(junk)))];
static uint32_t src_len;
static uint8_t slot_mem[sizeof(image) + 1024];
static uint32_t slot_len, slot_fail_at, slot_reads;

static int src_read(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	if (off > src_len || len > src_len - off) {
		return -EINVAL;
	}
	memcpy(buf, &src_mem[off], len);
	return (int)len;
}

static int slot_write(void *ctx, const uint8_t *data, size_t len)
{
	if (slot_len + len > slot_fail_at || slot_len + len > sizeof(slot_mem)) {
		return -ENOSPC;
	}
	memcpy(&slot_mem[slot_len], data, len);
	slot_len += (uint32_t)len;
	return 0;
}

/* Only what was written: a read beyond it is a fault of the dictionary. */
static int slot_read(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	if (off > slot_len || len > slot_len - off) {
		return -EFAULT;
	}
	memcpy(buf, &slot_mem[off], len);
	slot_reads++;
	return 0;
}

static const struct upd_src src = {.read = src_read};
static const struct upd_slot slot = {.write = slot_write, .read = slot_read};

static void load(const uint8_t *f, size_t len)
{
	memcpy(src_mem, f, len);
	src_len = (uint32_t)len;
	memset(slot_mem, 0xff, sizeof(slot_mem));
	slot_len = 0;
	slot_reads = 0;
	slot_fail_at = UINT32_MAX;
}

static int unpack(const uint8_t *k)
{
	struct upd_head h;
	int err = upd_head_read(&src, src_len, VEC_MODEL, sizeof(image), &h);

	return err != 0 ? err : upd_unpack(&src, src_len, &h, k, &slot);
}

/* ---- Tests ---------------------------------------------------------------------------- */

ZTEST(upd, test_kcv_as_the_tool)
{
	static const uint8_t want[UPD_KCV_LEN] = VEC_KCV;
	uint8_t kcv[UPD_KCV_LEN];

	zassert_ok(upd_kcv(key, kcv));
	zassert_mem_equal(kcv, want, sizeof(want), "the KCV is onrp_ota.py's");
}

ZTEST(upd, test_headers)
{
	static const uint8_t ver[4] = VEC_VERSION;
	struct upd_head h;

	load(file, sizeof(file));
	zassert_ok(upd_head_read(&src, src_len, VEC_MODEL, sizeof(image), &h));
	zassert_equal(h.ota_len, ONRP_OTA_FILE_HDR_UUID);
	zassert_equal(h.clear.image_len, sizeof(image));
	zassert_equal(h.clear.major, ver[0]);
	zassert_equal(h.clear.minor, ver[1]);
	zassert_equal(h.clear.revision, ver[2]);
	zassert_equal(h.clear.build, ver[3]);
	zassert_equal(upd_head_read(&src, src_len, VEC_MODEL + 1U, sizeof(image), &h), -ENODEV);
	zassert_equal(upd_head_read(&src, src_len, VEC_MODEL, sizeof(image) - 1U, &h), -EFBIG);
	zassert_equal(upd_head_read(&src, src_len - 1U, VEC_MODEL, sizeof(image), &h), -EBADMSG);
	src_mem[ONRP_OTA_FILE_HDR_UUID] = 2; /* Format */
	zassert_equal(upd_head_read(&src, src_len, VEC_MODEL, sizeof(image), &h), -ENOTSUP);
	src_mem[ONRP_OTA_FILE_HDR_UUID] = 1;
	src_mem[7] = 0x03; /* Vendor ID type: an EUI-64 */
	zassert_true(upd_head_read(&src, src_len, VEC_MODEL, sizeof(image), &h) < 0);
}

ZTEST(upd, test_unpack_into_the_slot)
{
	load(file, sizeof(file));
	zassert_ok(unpack(key));
	zassert_equal(slot_len, sizeof(image), "the whole image, once");
	zassert_mem_equal(slot_mem, image, sizeof(image));
	zassert_true(slot_reads > 0U, "the dictionary was read back from the slot");
}

ZTEST(upd, test_again_after_an_error)
{
	/* A failed run leaves nothing behind: the next one unpacks. */
	load(file, sizeof(file));
	slot_fail_at = 5000;
	zassert_equal(unpack(key), -ENOSPC, "the slot's error");
	load(file, sizeof(file));
	zassert_ok(unpack(key));
	zassert_mem_equal(slot_mem, image, sizeof(image));
}

ZTEST(upd, test_wrong_key)
{
	uint8_t other[UPD_KEY_LEN];

	memcpy(other, key, sizeof(other));
	other[15] ^= 0x01;
	load(file, sizeof(file));
	zassert_equal(unpack(other), -EACCES, "another key: the tag does not verify");
}

ZTEST(upd, test_damaged_file)
{
	load(file, sizeof(file));
	src_mem[src_len / 2] ^= 0x40;
	zassert_equal(unpack(key), -EACCES, "a changed octet: the tag does not verify");
	load(file, sizeof(file));
	src_mem[src_len - 1] ^= 0x01;
	zassert_equal(unpack(key), -EACCES, "a changed tag");
}

ZTEST(upd, test_image_not_the_named_one)
{
	load(bad, sizeof(bad));
	zassert_equal(unpack(key), -EBADMSG, "sealed right, but another hash in clear");
	zassert_equal(slot_len, sizeof(image), "unpacked all the same");
}

ZTEST(upd, test_sealed_but_no_stream)
{
	load(junk, sizeof(junk));
	zassert_equal(unpack(key), -EILSEQ, "the tag verifies, the image does not unpack");
}

ZTEST_SUITE(upd, NULL, NULL, NULL, NULL, NULL);
