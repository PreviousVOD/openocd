/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_MON_H
#define OPENOCD_TARGET_SH_SH_MON_H

int sh_mon_break_check(struct target *target, uint8_t *reason,
		       uint32_t timeout_ms);
int sh_mon_get_version(struct target *target, uint32_t *ver);
int sh_mon_write_memory(struct target *target, uint32_t addr, uint8_t size,
			uint32_t val);
int sh_mon_read_memory(struct target *target, uint32_t addr, uint8_t size,
		       uint32_t *val);
int sh_mon_write_block(struct target *target, uint32_t addr, uint8_t size,
		       const uint8_t *buffer, uint32_t count);
int sh_mon_read_block(struct target *target, uint32_t addr, uint8_t size,
		      uint8_t *buffer, uint32_t count);
int sh_mon_write_core_reg(struct target *target, uint32_t index,
			  uint32_t value);
int sh_mon_read_core_reg(struct target *target, uint32_t index,
			 uint32_t *value);
int sh_mon_go(struct target *target);

#endif