// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: every MAC PDU it sends fills its transport block.
 *
 * The radio sends whole transport blocks — the TBS of the MCS and the
 * packet length in subslots (TS 103 636-3 5.3) — and fills what the MAC
 * did not give it with zeros; the receiver gets the whole block. The MAC
 * fills it itself (TS 103 636-4 5.6: "if the MAC PDU content is not
 * full: include padding into the MAC PDU content to obtain the next
 * possible packet length"), with a Padding IE as the last part of the
 * PDU, "or just before the MIC when the MAC security is used", ciphered
 * and covered by the MIC like any other IE (6.4.3.8). The MIC is then the
 * last 5 octets of the block (5.9.1.2: "added to the end of the MAC
 * PDU"), where the receiver takes it. Without the padding the MIC sat in
 * front of the radio's zero fill and every sealed PDU failed its MIC on
 * the boards (4.2e bench test, doc/stack/mac.org).
 *
 * Beacons and plain PDUs get the same padding: no zero tail is left to
 * the radio.
 */

#include <errno.h>

#include <onrp/phy.h>

#include "core_priv.h"

int mac_tb_fill(struct onrp_mac_pdu_builder *b, uint8_t mcs, size_t tail)
{
	size_t len = onrp_mac_pdu_len(b) + tail;
	int ss = onrp_phy_subslots_for(mcs, len);
	int tbs = ss > 0 ? onrp_phy_tbs_bytes(mcs, (uint8_t)ss) : ss;

	if (tbs < 0) {
		return tbs;
	}

	/* Any count of padding octets has an encoding (6.4.3.8: 1, 2, or
	 * a length). The PHY takes the packet length from the PDU's length
	 * (onrp_phy_tx_plcf): a full block of ss subslots gives ss again. */
	int err = onrp_mac_pdu_add_padding(b, (size_t)tbs - len);

	return err < 0 ? err : ss;
}

int mac_tb_fill_to(struct onrp_mac_pdu_builder *b, uint8_t mcs, size_t tail, uint8_t subslots)
{
	size_t len = onrp_mac_pdu_len(b) + tail;
	int tbs = onrp_phy_tbs_bytes(mcs, subslots);

	if (tbs < 0 || (size_t)tbs < len) {
		return -EMSGSIZE;
	}

	int err = onrp_mac_pdu_add_padding(b, (size_t)tbs - len);

	return err < 0 ? err : subslots;
}
