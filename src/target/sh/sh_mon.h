/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_MON_H
#define OPENOCD_TARGET_SH_SH_MON_H

enum sh_mon_break_reason {
	SH_MON_BREAK_SOFT = 0x00,
	SH_MON_BREAK_HARD = 0x04,
	SH_MON_BREAK_STEP = 0x05,
	SH_MON_BREAK_UDI = 0x08,
	SH_MON_BREAK_FORCED = 0x0C,
};

int sh_mon_break_check(struct target *target, enum sh_mon_break_reason *reason,
	uint32_t timeout_ms);
int sh_mon_get_version(struct target *target, uint32_t *ver);
int sh_mon_write_memory(struct target *target, uint32_t addr, uint8_t size, uint32_t val);
int sh_mon_read_memory(struct target *target, uint32_t addr, uint8_t size, uint32_t *val);
int sh_mon_write_block(struct target *target,
	uint32_t addr,
	uint8_t size,
	const uint8_t *buffer,
	uint32_t count);
int sh_mon_read_block(struct target *target,
	uint32_t addr,
	uint8_t size,
	uint8_t *buffer,
	uint32_t count);
int sh_mon_write_core_reg(struct target *target, uint32_t index, uint32_t value);
int sh_mon_read_core_reg(struct target *target, uint32_t index, uint32_t *value);
int sh_mon_exec_insn(struct target *target, uint16_t opcode, uint32_t out, uint32_t *in);
int sh_mon_exec_seq(struct target *target,
	const uint16_t *opcodes,
	uint32_t count,
	uint32_t out,
	uint32_t *in);
int sh_mon_go(struct target *target);

#endif
