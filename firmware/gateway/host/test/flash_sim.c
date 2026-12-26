// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* flash_sim — see flash_sim.h. */

#include "flash_sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "esp_partition.h"
#include "esp_rom_crc.h"

#define SECTOR 4096U
#define FF     0xFFU

uint8_t *sim_flash;
bool sim_table_nodes, sim_table_other;

static unsigned int s_ops, s_cut_at;
static bool s_registered;

/* partitions_4mb.csv, as far as it matters here. */
static const esp_partition_t NVS = {.type = ESP_PARTITION_TYPE_DATA,
				    .subtype = ESP_PARTITION_SUBTYPE_DATA_NVS,
				    .address = 0x9000, .size = 0x6000, .erase_size = SECTOR,
				    .label = "nvs"};
static const esp_partition_t NODES = {.type = ESP_PARTITION_TYPE_DATA,
				      .subtype = ESP_PARTITION_SUBTYPE_DATA_NVS,
				      .address = 0x12000, .size = 0xe000, .erase_size = SECTOR,
				      .label = "nodes"};

void sim_init(void)
{
	sim_flash = mmap(NULL, SIM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (sim_flash == MAP_FAILED) {
		perror("mmap");
		exit(1);
	}
	memset(sim_flash, FF, SIM_SIZE);
}

int sim_start(int (*run)(void *arg), void *arg, unsigned int cut_at)
{
	int status = 0;
	pid_t pid;

	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		s_cut_at = cut_at;
		int r = run(arg);

		fflush(stdout);
		_exit(r);
	}
	if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) {
		return 98;
	}
	return WEXITSTATUS(status);
}

static bool power_goes(void)
{
	return ++s_ops == s_cut_at;
}

void sim_damage_nodes(void)
{
	for (uint32_t at = NODES.address; at < NODES.address + NODES.size; at += SECTOR) {
		/* the head of a page: state, sequence number, version, reserved, CRC */
		uint8_t head[32];
		uint32_t state = 0xFFFFFFFEU, crc;

		memset(head, FF, sizeof(head));
		memcpy(&head[0], &state, 4);
		memset(&head[4], 0, 4);
		head[4] = (uint8_t)((at - NODES.address) / SECTOR);
		head[8] = 0x10; /* counts down: far above today's */
		crc = esp_rom_crc32_le(0xFFFFFFFFU, &head[4], 24);
		memcpy(&head[28], &crc, 4);
		memset(&sim_flash[at], FF, SECTOR);
		memcpy(&sim_flash[at], head, sizeof(head));
	}
}

const esp_partition_t *esp_partition_find_first(esp_partition_type_t type,
						esp_partition_subtype_t subtype, const char *label)
{
	if (strcmp(label, NVS.label) == 0) {
		return &NVS;
	}
	return strcmp(label, NODES.label) == 0 && (sim_table_nodes || s_registered) ? &NODES : NULL;
}

esp_err_t esp_partition_register_external(esp_flash_t *chip, size_t offset, size_t size,
					  const char *label, esp_partition_type_t type,
					  esp_partition_subtype_t subtype,
					  const esp_partition_t **out)
{
	/* What ESP-IDF refuses: a place that a partition of the table has. */
	if (chip != NULL || sim_table_nodes || sim_table_other || offset != NODES.address ||
	    size != NODES.size || strcmp(label, NODES.label) != 0) {
		return ESP_ERR_INVALID_ARG;
	}
	s_registered = true;
	return ESP_OK;
}

esp_err_t esp_partition_read(const esp_partition_t *p, size_t at, void *dst, size_t len)
{
	if (at + len > p->size) {
		return ESP_ERR_INVALID_SIZE;
	}
	memcpy(dst, &sim_flash[p->address + at], len);
	return ESP_OK;
}

esp_err_t esp_partition_write(const esp_partition_t *p, size_t at, const void *src, size_t len)
{
	const uint8_t *b = src;
	bool cut = power_goes();

	if (at + len > p->size) {
		return ESP_ERR_INVALID_SIZE;
	}
	for (size_t i = 0; i < (cut ? len / 2U : len); i++) {
		sim_flash[p->address + at + i] &= b[i];
	}
	if (cut) {
		_exit(SIM_CUT);
	}
	return ESP_OK;
}

esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t at, size_t len)
{
	if (at + len > p->size || at % SECTOR != 0U || len % SECTOR != 0U) {
		return ESP_ERR_INVALID_SIZE;
	}
	for (size_t s = 0; s < len; s += SECTOR) {
		bool cut = power_goes();

		memset(&sim_flash[p->address + at + s], FF, cut ? SECTOR / 2U : SECTOR);
		if (cut) {
			_exit(SIM_CUT);
		}
	}
	return ESP_OK;
}

esp_err_t esp_partition_read_raw(const esp_partition_t *p, size_t at, void *dst, size_t len)
{
	return esp_partition_read(p, at, dst, len);
}

esp_err_t esp_partition_write_raw(const esp_partition_t *p, size_t at, const void *src, size_t len)
{
	return esp_partition_write(p, at, src, len);
}

uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t *buf, uint32_t len)
{
	crc = ~crc;
	while (len-- > 0U) {
		crc ^= *buf++;
		for (int i = 0; i < 8; i++) {
			crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
		}
	}
	return ~crc;
}

const char *esp_err_to_name(esp_err_t err)
{
	static char s[12];

	(void)snprintf(s, sizeof(s), "0x%x", (unsigned int)err);
	return s;
}
