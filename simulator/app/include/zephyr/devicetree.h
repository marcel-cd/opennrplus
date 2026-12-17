// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Zephyr's <zephyr/devicetree.h> for an app in the simulator: a node of
 * the devicetree is its name (DT_ALIAS(led0): "led0"), and every one the
 * app names exists. The board's devicetree is not read.
 */

#ifndef SIM_ZEPHYR_DEVICETREE_H_
#define SIM_ZEPHYR_DEVICETREE_H_

#define DT_ALIAS(alias)          #alias
#define DT_NODELABEL(label)      #label
#define DT_CHOSEN(prop)          #prop
#define DT_NODE_EXISTS(node_id)  1
#define DT_HAS_ALIAS(alias)      1
#define DT_NODE_HAS_STATUS(node_id, status) 1
#define DT_NODE_HAS_STATUS_OKAY(node_id)    1

#endif /* SIM_ZEPHYR_DEVICETREE_H_ */
