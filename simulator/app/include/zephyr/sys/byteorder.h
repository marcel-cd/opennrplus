// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Zephyr's <zephyr/sys/byteorder.h> for an app in the simulator: octets
 * to and from numbers, little and big endian. */

#ifndef SIM_ZEPHYR_SYS_BYTEORDER_H_
#define SIM_ZEPHYR_SYS_BYTEORDER_H_

#include <stdint.h>

static inline void sys_put_le16(uint16_t v, uint8_t *p)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

static inline void sys_put_le24(uint32_t v, uint8_t *p)
{
	sys_put_le16((uint16_t)v, p);
	p[2] = (uint8_t)(v >> 16);
}

static inline void sys_put_le32(uint32_t v, uint8_t *p)
{
	sys_put_le16((uint16_t)v, p);
	sys_put_le16((uint16_t)(v >> 16), &p[2]);
}

static inline void sys_put_le64(uint64_t v, uint8_t *p)
{
	sys_put_le32((uint32_t)v, p);
	sys_put_le32((uint32_t)(v >> 32), &p[4]);
}

static inline void sys_put_be16(uint16_t v, uint8_t *p)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static inline void sys_put_be24(uint32_t v, uint8_t *p)
{
	p[0] = (uint8_t)(v >> 16);
	sys_put_be16((uint16_t)v, &p[1]);
}

static inline void sys_put_be32(uint32_t v, uint8_t *p)
{
	sys_put_be16((uint16_t)(v >> 16), p);
	sys_put_be16((uint16_t)v, &p[2]);
}

static inline void sys_put_be64(uint64_t v, uint8_t *p)
{
	sys_put_be32((uint32_t)(v >> 32), p);
	sys_put_be32((uint32_t)v, &p[4]);
}

static inline uint16_t sys_get_le16(const uint8_t *p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}

static inline uint32_t sys_get_le24(const uint8_t *p)
{
	return sys_get_le16(p) | ((uint32_t)p[2] << 16);
}

static inline uint32_t sys_get_le32(const uint8_t *p)
{
	return sys_get_le16(p) | ((uint32_t)sys_get_le16(&p[2]) << 16);
}

static inline uint64_t sys_get_le64(const uint8_t *p)
{
	return sys_get_le32(p) | ((uint64_t)sys_get_le32(&p[4]) << 32);
}

static inline uint16_t sys_get_be16(const uint8_t *p)
{
	return (uint16_t)((p[0] << 8) | p[1]);
}

static inline uint32_t sys_get_be24(const uint8_t *p)
{
	return ((uint32_t)p[0] << 16) | sys_get_be16(&p[1]);
}

static inline uint32_t sys_get_be32(const uint8_t *p)
{
	return ((uint32_t)sys_get_be16(p) << 16) | sys_get_be16(&p[2]);
}

static inline uint64_t sys_get_be64(const uint8_t *p)
{
	return ((uint64_t)sys_get_be32(p) << 32) | sys_get_be32(&p[4]);
}

/* The PC, as the nRF91, is little endian. */
#define sys_cpu_to_le16(v) ((uint16_t)(v))
#define sys_cpu_to_le32(v) ((uint32_t)(v))
#define sys_le16_to_cpu(v) ((uint16_t)(v))
#define sys_le32_to_cpu(v) ((uint32_t)(v))
#define sys_cpu_to_be16(v) __builtin_bswap16((uint16_t)(v))
#define sys_cpu_to_be32(v) __builtin_bswap32((uint32_t)(v))
#define sys_be16_to_cpu(v) __builtin_bswap16((uint16_t)(v))
#define sys_be32_to_cpu(v) __builtin_bswap32((uint32_t)(v))

#endif /* SIM_ZEPHYR_SYS_BYTEORDER_H_ */
