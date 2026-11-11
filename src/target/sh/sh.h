/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_H
#define OPENOCD_TARGET_SH_SH_H

#include <target/register.h>
#include <target/target.h>
#include <target/target_type.h>

#include "sh_mon.h"
#include "sh_udi.h"
#include "sh_hbc.h"

#define SH_OPT_FAMILY_MAX 4

/* From GDB register types */
enum sh_reg_model {
	SH_REG_MODEL_SH,
	SH_REG_MODEL_SH3,
	SH_REG_MODEL_SH3E,
	SH_REG_MODEL_SH2E,
	SH_REG_MODEL_SH2A,
	SH_REG_MODEL_SH2A_NOFPU,
	SH_REG_MODEL_SH_DSP,
	SH_REG_MODEL_SH3_DSP,
	SH_REG_MODEL_SH4,
	SH_REG_MODEL_SH4_NOFPU,
	SH_REG_MODEL_SH4AL_DSP,
	SH_REG_MODEL_INVALID,
};

struct sh_reg {
	struct target *target;
	struct reg_data_type data_type;
	const struct sh_reg_info *reg;
	uint8_t value[16];
};

struct sh_opt {
	char *monitor;

	bool no_idcode;

	uint32_t cpu_boot;

	union {
		uint32_t u;
		struct {
			uint32_t family : 4;
			uint32_t loader : 4;
			uint32_t packer : 2;
		};
	} ase_boot;
	uint32_t ase_break;

	bool has_hsram;
	uint32_t hsram_base;
	uint32_t hsram_size;
	uint32_t hsram_page;

	enum sh_reg_model reg_model;
	uint32_t reg_banks;

	uint32_t hbc_arg;

	uint16_t swbp_instr;
	uint16_t swbp_offset;
};

struct sh_info {
	struct sh_opt opt;
	struct sh_udi udi;
	struct sh_hbc hbc;

	uint32_t timeout_ms;

	struct reg_cache *reg_cache;

	uint8_t *arch_reg_buffer;

	struct sh_reg *arch_reg;
	uint32_t arch_reg_len;

	uint32_t sr_break;

	uint32_t pc_reset;
	uint32_t sp_reset;
};

struct sh_info *target_to_sh(const struct target *target);
void sh_memory_store(struct target *target, uint8_t *buffer, uint32_t size, uint32_t value);
void sh_memory_load(struct target *target, const uint8_t *buffer, uint32_t size, uint32_t *value);

#endif	/* OPENOCD_TARGET_SH_SH_H */
