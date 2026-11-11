/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_MEM_H
#define OPENOCD_TARGET_SH_SH_MEM_H

int sh_mem_read(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count,
	uint8_t *buffer);
int sh_mem_write(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count,
	const uint8_t *buffer);

int sh_mem_read8(struct target *target, target_addr_t address, uint8_t *value);
int sh_mem_write8(struct target *target, target_addr_t address, uint8_t value);
int sh_mem_read16(struct target *target, target_addr_t address, uint16_t *value);
int sh_mem_write16(struct target *target, target_addr_t address, uint16_t value);
int sh_mem_read32(struct target *target, target_addr_t address, uint32_t *value);
int sh_mem_write32(struct target *target, target_addr_t address, uint32_t value);

#endif	/* OPENOCD_TARGET_SH_SH_MEM_H */
