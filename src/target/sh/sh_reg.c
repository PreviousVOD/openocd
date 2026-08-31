/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <helper/log.h>
#include <target/register.h>
#include <helper/time_support.h>
#include <target/target.h>
#include <target/target_type.h>

#include "sh.h"
#include "sh_mon.h"
#include "sh_reg.h"

#define SH_REG_SIZE 4

#define SH_REG_MODEL_ENTRY(x) { .list = x, .len = ARRAY_SIZE(x) }

/* TODO: Mark float registers here. */
struct sh_reg_info {
	const char *name;
	int idx_gdb;
	int idx_mon;
};

struct sh_reg_model_info {
	const struct sh_reg_info *list;
	size_t len;
};

enum {
	SH_MON_REG_IDX_R0 = 0,
	SH_MON_REG_IDX_R1,
	SH_MON_REG_IDX_R2,
	SH_MON_REG_IDX_R3,
	SH_MON_REG_IDX_R4,
	SH_MON_REG_IDX_R5,
	SH_MON_REG_IDX_R6,
	SH_MON_REG_IDX_R7,
	SH_MON_REG_IDX_SR,
	SH_MON_REG_IDX_GBR,
	SH_MON_REG_IDX_VBR,
	SH_MON_REG_IDX_PC,
	SH_MON_REG_IDX_PR,
	SH_MON_REG_IDX_MACH,
	SH_MON_REG_IDX_MACL,
	SH_MON_REG_IDX_R8,
	SH_MON_REG_IDX_R9,
	SH_MON_REG_IDX_R10,
	SH_MON_REG_IDX_R11,
	SH_MON_REG_IDX_R12,
	SH_MON_REG_IDX_R13,
	SH_MON_REG_IDX_R14,
	SH_MON_REG_IDX_R15,
	SH_MON_REG_IDX_INVALID = -1,
};

static const struct sh_reg_info sh_regs_sh[] = {
	{ "r0", 0, SH_MON_REG_IDX_R0 },
	{ "r1", 1, SH_MON_REG_IDX_R1 },
	{ "r2", 2, SH_MON_REG_IDX_R2 },
	{ "r3", 3, SH_MON_REG_IDX_R3 },
	{ "r4", 4, SH_MON_REG_IDX_R4 },
	{ "r5", 5, SH_MON_REG_IDX_R5 },
	{ "r6", 6, SH_MON_REG_IDX_R6 },
	{ "r7", 7, SH_MON_REG_IDX_R7 },
	{ "r8", 8, SH_MON_REG_IDX_R8 },
	{ "r9", 9, SH_MON_REG_IDX_R9 },
	{ "r10", 10, SH_MON_REG_IDX_R10 },
	{ "r11", 11, SH_MON_REG_IDX_R11 },
	{ "r12", 12, SH_MON_REG_IDX_R12 },
	{ "r13", 13, SH_MON_REG_IDX_R13 },
	{ "r14", 14, SH_MON_REG_IDX_R14 },
	{ "r15", 15, SH_MON_REG_IDX_R15 },
	{ "pc", 16, SH_MON_REG_IDX_PC },
	{ "pr", 17, SH_MON_REG_IDX_PR },
	{ "gbr", 18, SH_MON_REG_IDX_GBR },
	{ "vbr", 19, SH_MON_REG_IDX_VBR },
	{ "mach", 20, SH_MON_REG_IDX_MACH },
	{ "macl", 21, SH_MON_REG_IDX_MACL },
	{ "sr", 22, SH_MON_REG_IDX_SR },
};

static const struct sh_reg_info sh_regs_sh2a[] = {
	{ "r0", 0, SH_MON_REG_IDX_R0 },
	{ "r1", 1, SH_MON_REG_IDX_R1 },
	{ "r2", 2, SH_MON_REG_IDX_R2 },
	{ "r3", 3, SH_MON_REG_IDX_R3 },
	{ "r4", 4, SH_MON_REG_IDX_R4 },
	{ "r5", 5, SH_MON_REG_IDX_R5 },
	{ "r6", 6, SH_MON_REG_IDX_R6 },
	{ "r7", 7, SH_MON_REG_IDX_R7 },
	{ "r8", 8, SH_MON_REG_IDX_R8 },
	{ "r9", 9, SH_MON_REG_IDX_R9 },
	{ "r10", 10, SH_MON_REG_IDX_R10 },
	{ "r11", 11, SH_MON_REG_IDX_R11 },
	{ "r12", 12, SH_MON_REG_IDX_R12 },
	{ "r13", 13, SH_MON_REG_IDX_R13 },
	{ "r14", 14, SH_MON_REG_IDX_R14 },
	{ "r15", 15, SH_MON_REG_IDX_R15 },
	{ "pc", 16, SH_MON_REG_IDX_PC },
	{ "pr", 17, SH_MON_REG_IDX_PR },
	{ "gbr", 18, SH_MON_REG_IDX_GBR },
	{ "vbr", 19, SH_MON_REG_IDX_VBR },
	{ "mach", 20, SH_MON_REG_IDX_MACH },
	{ "macl", 21, SH_MON_REG_IDX_MACL },
	{ "sr", 22, SH_MON_REG_IDX_SR },
	{ "fpul", 23, SH_MON_REG_IDX_INVALID },
	{ "fpscr", 24, SH_MON_REG_IDX_INVALID },
};

static const struct sh_reg_model_info sh_reg_models[] = {
	[SH_REG_MODEL_SH] = SH_REG_MODEL_ENTRY(sh_regs_sh),
	[SH_REG_MODEL_SH2A] = SH_REG_MODEL_ENTRY(sh_regs_sh2a),
	[SH_REG_MODEL_INVALID] = {},
};

static int sh_reg_get_list(struct target *target,
			   const struct sh_reg_info **list, uint32_t *len)
{
	struct sh_info *sh = target_to_sh(target);

	if (sh->opt.reg_model >= SH_REG_MODEL_INVALID)
		return ERROR_FAIL;

	if (list != NULL)
		*list = sh_reg_models[sh->opt.reg_model].list;

	if (len != NULL)
		*len = sh_reg_models[sh->opt.reg_model].len;

	return 0;
}

int sh_reg_get(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	uint32_t value;
	if (ri->idx_mon != SH_MON_REG_IDX_INVALID) {
		LOG_TARGET_DEBUG(target, "direct reg read, %" PRIu32,
				 ri->idx_mon);
		ret = sh_mon_read_core_reg(target, ri->idx_mon, &value);
		if (ret != ERROR_OK)
			return ret;
	} else {
		LOG_TARGET_DEBUG(target, "indirect reg read, %" PRIu32,
				 ri->idx_gdb);
		/* TODO: Add instruction injection read */
		value = 0x55AADEAD;
	}

	buf_set_u32(reg->value, 0, 32, value);
	reg->valid = true;
	reg->dirty = false;

	return 0;
}

int sh_reg_set(struct reg *reg, uint8_t *buf)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	uint32_t value = buf_get_u32(buf, 0, 32);

	if (ri->idx_mon != SH_MON_REG_IDX_INVALID) {
		LOG_TARGET_DEBUG(target, "direct reg write, %" PRIu32,
				 ri->idx_mon);
		ret = sh_mon_write_core_reg(target, ri->idx_mon, value);
		if (ret != ERROR_OK)
			return ret;
	} else {
		LOG_TARGET_DEBUG(target, "indirect reg write, %" PRIu32,
				 ri->idx_gdb);
		/* TODO: Add instruction injection write */
	}

	buf_set_u32(reg->value, 0, 32, value);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static struct reg_arch_type sh_reg_type = {
	.get = sh_reg_get,
	.set = sh_reg_set,
};

int sh_reg_setup_cache(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "building reg cache");

	struct reg_cache **p_cache =
		register_get_last_cache_p(&target->reg_cache);

	struct reg_cache *cache = calloc(1, sizeof(*cache));
	if (!cache)
		return ERROR_FAIL;

	cache->name = "sh registers";

	uint32_t arch_reg_count;
	const struct sh_reg_info *arch_ri_list;

	ret = sh_reg_get_list(target, &arch_ri_list, &arch_reg_count);
	if (ret != ERROR_OK) {
		free(cache);
		return ret;
	}

	struct sh_reg *arch_reg_list =
		calloc(arch_reg_count, sizeof(struct sh_reg));
	if (!arch_reg_list) {
		free(cache);

		return ERROR_FAIL;
	}

	cache->num_regs = arch_reg_count;
	cache->reg_list = calloc(arch_reg_count, sizeof(struct reg));
	if (!cache->reg_list) {
		free(arch_reg_list);
		free(cache);

		return ERROR_FAIL;
	}

	uint8_t *reg_values = calloc(arch_reg_count, SH_REG_SIZE);
	if (!reg_values) {
		free(arch_reg_list);
		free(cache->reg_list);
		free(cache);

		return ERROR_FAIL;
	}

	for (unsigned int i = 0; i < cache->num_regs; i++) {
		arch_reg_list[i].reg = &arch_ri_list[i];
		arch_reg_list[i].target = target;

		cache->reg_list[i].name = arch_ri_list[i].name;
		cache->reg_list[i].number = i;
		cache->reg_list[i].size = 32;
		cache->reg_list[i].value = &reg_values[i * 4];
		cache->reg_list[i].exist = true;
		cache->reg_list[i].type = &sh_reg_type;
		cache->reg_list[i].arch_info = &arch_reg_list[i];
		cache->reg_list[i].dirty = false;
		cache->reg_list[i].valid = false;
	}

	sh->reg_cache = cache;
	sh->reg_arch = arch_reg_list;
	sh->reg_arch_len = arch_reg_count;

	*p_cache = cache;

	LOG_TARGET_DEBUG(target, "reg cache cpu=%" PRIu32 ", count=%" PRIu32,
			 sh->opt.reg_model, arch_reg_count);

	return 0;
}