// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Transport block sizes, TS 103 636-3 5.3 (μ = 1, β = 1, one spatial
 * stream), as constant expressions: tbs.c looks them up at runtime, the
 * build checks the settings file with them (plan 4.10,
 * src/conf/conf_check.c). Row = MCS 0..4, column = packet length 1..16
 * subslots, in bits; 0 = nothing fits, -1 = not supported.
 */

#ifndef ONRP_PHY_TBS_TABLE_H_
#define ONRP_PHY_TBS_TABLE_H_

#define ONRP_PHY_TBS_COL(n, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, \
			 a16)                                                                     \
	((n) == 1    ? (a1)                                                                       \
	 : (n) == 2  ? (a2)                                                                       \
	 : (n) == 3  ? (a3)                                                                       \
	 : (n) == 4  ? (a4)                                                                       \
	 : (n) == 5  ? (a5)                                                                       \
	 : (n) == 6  ? (a6)                                                                       \
	 : (n) == 7  ? (a7)                                                                       \
	 : (n) == 8  ? (a8)                                                                       \
	 : (n) == 9  ? (a9)                                                                       \
	 : (n) == 10 ? (a10)                                                                      \
	 : (n) == 11 ? (a11)                                                                      \
	 : (n) == 12 ? (a12)                                                                      \
	 : (n) == 13 ? (a13)                                                                      \
	 : (n) == 14 ? (a14)                                                                      \
	 : (n) == 15 ? (a15)                                                                      \
	 : (n) == 16 ? (a16)                                                                      \
		     : -1)

/* Bits of MCS m, n subslots; -1 outside the table. */
#define ONRP_PHY_TBS_BITS(m, n)                                                                   \
	((m) == 0   ? ONRP_PHY_TBS_COL(n, 0, 136, 264, 400, 536, 664, 792, 920, 1064, 1192, 1320, \
				     1448, 1576, 1704, 1864, 1992)                                \
	 : (m) == 1 ? ONRP_PHY_TBS_COL(n, 32, 296, 552, 824, 1096, 1352, 1608, 1864, 2104, 2360,  \
				     2616, 2872, 3128, 3384, 3704, 3960)                          \
	 : (m) == 2 ? ONRP_PHY_TBS_COL(n, 56, 456, 856, 1256, 1640, 2024, 2360, 2744, 3192, 3576, \
				     3960, 4320, 4768, 5152, 5536, -1)                            \
	 : (m) == 3 ? ONRP_PHY_TBS_COL(n, 88, 616, 1128, 1672, 2168, 2680, 3192, 3704, 4256,      \
				     4768, 5280, -1, -1, -1, -1, -1)                              \
	 : (m) == 4 ? ONRP_PHY_TBS_COL(n, 144, 936, 1736, 2488, 3256, 4024, 4832, 5600, -1, -1,   \
				     -1, -1, -1, -1, -1, -1)                                      \
		    : -1)

/* Octets; -1 not supported. */
#define ONRP_PHY_TBS_OCTETS(m, n)                                                                 \
	(ONRP_PHY_TBS_BITS(m, n) < 0 ? -1 : ONRP_PHY_TBS_BITS(m, n) / 8)

#endif /* ONRP_PHY_TBS_TABLE_H_ */
