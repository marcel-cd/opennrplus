// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The software update as a node's app sees it: the events of the `update`
 * hook and the state onrp_node_update_status() reads. Part of
 * <onrp/node.h>, which includes it; its documentation comments are in
 * doc/node/api.org (make -C doc api): no plan numbers or rule IDs in
 * those. The update itself: <onrp/ota.h>, TS 103 874-4.
 */

#ifndef ONRP_OTA_EVT_H_
#define ONRP_OTA_EVT_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/ota_msg.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @name Configuration data and the update */

/** What the update does on this node now: `state` of `struct onrp_ota_status`. */
enum onrp_ota_state {
	/**
	 * Nothing to do: no update is announced, it is not for this node, the
	 * node has no store, or it has the file and no children to pass it to.
	 */
	ONRP_OTA_IDLE,
	/** The node fetches the file from its parent, or waits for its turn there. */
	ONRP_OTA_RETRIEVE,
	ONRP_OTA_DISTRIBUTE, /**< A router, the sink: it has the whole file and passes it on. */
};

/** What happened: `type` of `struct onrp_ota_evt`. */
enum onrp_ota_evt_type {
	ONRP_OTA_EVT_STARTED,  /**< The first block came from the parent; `total` is the file's length. */
	ONRP_OTA_EVT_PROGRESS, /**< Another 10 % came: `percent`, `offset`. */
	/**
	 * The whole file is here and its check sum is right; `for_this_device`
	 * says whether it is for this device.
	 */
	ONRP_OTA_EVT_COMPLETE,
	ONRP_OTA_EVT_FAILED,   /**< The transfer, the check or taking it into use failed: `why`. */
	/** The file is not for this device and it does not route: it stays out of this update. */
	ONRP_OTA_EVT_SKIPPED,
	/** Take the file into use now. The `take_update` hook gets this one, not the `update` hook. */
	ONRP_OTA_EVT_TAKE,
	/** The node asked its parent for the file and waits for its turn. */
	ONRP_OTA_EVT_ASKED,
};

/** Why an update failed: `why` of `struct onrp_ota_evt`. */
enum onrp_ota_why {
	ONRP_OTA_WHY_NONE,      /**< No failure. */
	ONRP_OTA_WHY_ABORTED,   /**< The node's parent ended the transfer with an error. */
	ONRP_OTA_WHY_LENGTH,    /**< The file's length is not the one the network announced. */
	ONRP_OTA_WHY_CHECK,     /**< The file's check sum is wrong: it is fetched again. */
	ONRP_OTA_WHY_STORE,     /**< The device's store failed or is too small for the file. */
	ONRP_OTA_WHY_HIGH_LOAD, /**< The node's parent is busy; the node asks again later. */
	/**
	 * Taking the file into use failed: no update key, or the file did not
	 * decrypt, unpack or check; or, after the restart, the new image did
	 * not start (the boot loader refused its signature, or the image did
	 * not reach the network within `CONFIG_ONRP_NODE_UPDATE_CONFIRM_S`
	 * seconds and the boot loader went back). The device runs on with the
	 * software it had and does not take the same file of the same update
	 * again.
	 */
	ONRP_OTA_WHY_TAKE,
};

/** An event of the software update, as the `update` and `take_update` hooks get it. */
struct onrp_ota_evt {
	uint8_t type;     /**< What happened: an `enum onrp_ota_evt_type`. */
	uint8_t why;      /**< With `ONRP_OTA_EVT_FAILED`: an `enum onrp_ota_why`. */
	uint8_t process_id; /**< The update's number, as the network announces it. */
	uint16_t image_id;  /**< The file's ID. */
	uint8_t percent;  /**< How much of the file the node has, 0 to 100, in steps of 10. */
	/**
	 * The file is for this device: its product and hardware model, and
	 * not the version it runs. False until `header_read` is true.
	 */
	bool for_this_device;
	/**
	 * The file's header is read: `for_this_device` says whose the file
	 * is. False with `ONRP_OTA_EVT_STARTED` of a new file, which comes
	 * before its first block is read; true once the node has the file's
	 * first 82 octets at the latest, and always with
	 * `ONRP_OTA_EVT_SKIPPED` and `ONRP_OTA_EVT_COMPLETE`.
	 */
	bool header_read;
	uint32_t offset;  /**< Bytes of the file the node has, counted from its start. */
	uint32_t total;   /**< The file's length in bytes; 0 before the first block. */
};

/** The update's counters since the node was set up: `stats` of `struct onrp_ota_status`. */
struct onrp_ota_stats {
	uint32_t msg_in;     /**< Update messages received. */
	uint32_t msg_out;    /**< Update messages sent. */
	uint32_t bad;        /**< Messages received that did not decode. */
	uint32_t blocks_in;  /**< Blocks of the file received. */
	uint32_t blocks_out; /**< Blocks of the file sent to children. */
	uint32_t high_load;  /**< "Busy" answers: sent as a parent, heard as a child. */
	uint32_t served;     /**< Children that got the whole file from this node. */
	uint32_t queued;     /**< Children that had to wait for their turn. */
	uint32_t reads;      /**< Reads of the device's store. */
	uint32_t passes;     /**< Times it sent the file once through its window to several children. */
	uint32_t pass_out;   /**< Blocks it sent into its window. */
};

/** Where the software update stands on a node: filled by `onrp_node_update_status()`. */
struct onrp_ota_status {
	uint8_t state;      /**< What it does now: an `enum onrp_ota_state`. */
	bool has_control;   /**< The network announces an update; `control` is valid. */
	/**
	 * What the network announces: `control.process_id` the update's
	 * number, `control.image_id` the file's ID, `control.image_len` the
	 * image's length and `control.action` (0 off, 1 pass the file on, 2
	 * take it into use).
	 */
	struct onrp_ota_ctl control;
	bool complete;      /**< The node has the whole file, checked. */
	/**
	 * The file is for this device: its product and hardware model, and
	 * not the version it runs. False until `header_read` is true.
	 */
	bool for_this_device;
	/**
	 * The file's header is read: `for_this_device` says whose the file
	 * is. False before the node has the file's first 82 octets, and for
	 * a moment while it checks the whole file after its transfer (it
	 * reads the header again from its store).
	 */
	bool header_read;
	uint32_t parent;    /**< The Long RD ID of the parent it fetches from now; 0: none. */
	uint32_t offset;    /**< Bytes of the file it has, counted from its start. */
	uint32_t total;     /**< The file's length in bytes; 0: not known yet. */
	uint8_t serving;    /**< 1 while it passes the file on to a child; one child at a time. */
	uint8_t waiting;    /**< 1 while it waits before it asks its parent again. */
	bool started;       /**< True while the node has asked its parent and waits for the first block. */
	/** Bytes per second now: received from its parent, or sent to the child it serves. */
	uint32_t rate;
	uint32_t child;     /**< The Long RD ID of the child it serves; 0: none. */
	uint32_t child_offset; /**< How far into the file that child is, in bytes. */
	bool child_fast;    /**< That child gets the file in airtime of its own, not as messages. */
	uint8_t queue_count;    /**< Children that wait for their turn. */
	uint32_t queue[8];  /**< The first of them by Long RD ID, in order. */
	struct onrp_ota_stats stats; /**< Counters: `struct onrp_ota_stats`. */
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_OTA_EVT_H_ */
