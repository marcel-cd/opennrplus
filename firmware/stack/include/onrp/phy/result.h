// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: the outcome of an operation (ONRP_PHY_EVT_OP_DONE).
 * Every backend maps its own result codes onto these (nrf91: the
 * modem's). Part of <onrp/phy.h>; include that.
 *
 * Scheduling calls (onrp_phy_tx() etc.) return 0 or a negative errno
 * for what is wrong with the request itself; what happens to an
 * accepted request arrives later as one of these.
 */

#ifndef ONRP_PHY_RESULT_H_
#define ONRP_PHY_RESULT_H_

#ifdef __cplusplus
extern "C" {
#endif

enum onrp_phy_result {
	ONRP_PHY_OK = 0,
	/* HARQ response sent as feedback format 6: the receiver's soft
	 * buffer ran out, the sender restarts with RV 0 (TS 103 636-4
	 * 5.5.2, Table 6.2.2-2f). */
	ONRP_PHY_OK_HARQ_RESET,
	/* LBT found the channel busy; nothing was sent. */
	ONRP_PHY_ERR_LBT_BUSY,
	/* The start time had passed, or was too close for the radio. */
	ONRP_PHY_ERR_LATE,
	/* Immediate start impossible: another operation is running. */
	ONRP_PHY_ERR_BUSY,
	/* Overlaps another scheduled operation, or its handle is in use. */
	ONRP_PHY_ERR_CONFLICT,
	/* Cancelled (onrp_phy_cancel(), power down). */
	ONRP_PHY_ERR_CANCELED,
	/* A HARQ response that never reached the radio. */
	ONRP_PHY_ERR_NOT_SENT,
	/* Invalid parameter: carrier, size, header, duration, network ID. */
	ONRP_PHY_ERR_INVALID,
	/* TX power above what the radio may send. */
	ONRP_PHY_ERR_TX_POWER,
	/* Not possible in this state or power profile. */
	ONRP_PHY_ERR_NOT_ALLOWED,
	/* The radio ran out of resources. */
	ONRP_PHY_ERR_NO_MEMORY,
	/* Radio fault: hardware, RF state, temperature. */
	ONRP_PHY_ERR_RADIO,
	ONRP_PHY_RESULT_COUNT,
};

/* Name for logs; "?" for a value out of range. */
const char *onrp_phy_result_str(int result);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_RESULT_H_ */
