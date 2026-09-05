/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <helper/log.h>
#include <target/register.h>
#include <helper/time_support.h>
#include <helper/list.h>
#include <target/target.h>
#include <target/target_type.h>

#include "sh.h"
#include "sh_mon.h"
#include "sh_reg.h"

#define SH_REG_SIZE 4

#define SH_REG_ACC_SEQ_LEN 16

#define SH_REG_GROUP_ENTRY(x) { .regs = x, .len = ARRAY_SIZE(x) }
#define SH_REG_MODEL_ENTRY(x) { .groups = x, .len = ARRAY_SIZE(x) }

struct sh_reg_acc_info {
	uint32_t rd_len;
	uint16_t rd_seq[SH_REG_ACC_SEQ_LEN];

	uint32_t wr_len;
	uint16_t wr_seq[SH_REG_ACC_SEQ_LEN];
};

/* TODO: Mark float registers here. */
struct sh_reg_info {
	const char *name;
	int idx_gdb;
	int idx_mon;
	const struct sh_reg_acc_info *acc;
};

struct sh_reg_group_info {
	const struct sh_reg_info *regs;
	size_t len;
};

struct sh_reg_model_info {
	const struct sh_reg_group_info *groups;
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
	SH_MON_REG_IDX_TBR,
	SH_MON_REG_IDX_INVALID = -1,
};

static const struct sh_reg_info sh_regs_gs[] = {
	{ "r0", 0, SH_MON_REG_IDX_R0, .acc = NULL },
	{ "r1", 1, SH_MON_REG_IDX_R1, .acc = NULL },
	{ "r2", 2, SH_MON_REG_IDX_R2, .acc = NULL },
	{ "r3", 3, SH_MON_REG_IDX_R3, .acc = NULL },
	{ "r4", 4, SH_MON_REG_IDX_R4, .acc = NULL },
	{ "r5", 5, SH_MON_REG_IDX_R5, .acc = NULL },
	{ "r6", 6, SH_MON_REG_IDX_R6, .acc = NULL },
	{ "r7", 7, SH_MON_REG_IDX_R7, .acc = NULL },
};

static const struct sh_reg_info sh_regs_sh2[] = {
	{ "r8", 8, SH_MON_REG_IDX_R8, .acc = NULL },
	{ "r9", 9, SH_MON_REG_IDX_R9, .acc = NULL },
	{ "r10", 10, SH_MON_REG_IDX_R10, .acc = NULL },
	{ "r11", 11, SH_MON_REG_IDX_R11, .acc = NULL },
	{ "r12", 12, SH_MON_REG_IDX_R12, .acc = NULL },
	{ "r13", 13, SH_MON_REG_IDX_R13, .acc = NULL },
	{ "r14", 14, SH_MON_REG_IDX_R14, .acc = NULL },
	{ "r15", 15, SH_MON_REG_IDX_R15, .acc = NULL },
	{ "pc", 16, SH_MON_REG_IDX_PC, .acc = NULL },
	{ "sr", 22, SH_MON_REG_IDX_SR, .acc = NULL },
	{ "gbr", 18, SH_MON_REG_IDX_GBR, .acc = NULL },
	{ "vbr", 19, SH_MON_REG_IDX_VBR, .acc = NULL },
	{ "mach", 20, SH_MON_REG_IDX_MACH, .acc = NULL },
	{ "macl", 21, SH_MON_REG_IDX_MACL, .acc = NULL },
	{ "pr", 17, SH_MON_REG_IDX_PR, .acc = NULL },
};

static const struct sh_reg_info sh_regs_sh2a[] = {
	{ "r8", 8, SH_MON_REG_IDX_R8, .acc = NULL },
	{ "r9", 9, SH_MON_REG_IDX_R9, .acc = NULL },
	{ "r10", 10, SH_MON_REG_IDX_R10, .acc = NULL },
	{ "r11", 11, SH_MON_REG_IDX_R11, .acc = NULL },
	{ "r12", 12, SH_MON_REG_IDX_R12, .acc = NULL },
	{ "r13", 13, SH_MON_REG_IDX_R13, .acc = NULL },
	{ "r14", 14, SH_MON_REG_IDX_R14, .acc = NULL },
	{ "r15", 15, SH_MON_REG_IDX_R15, .acc = NULL },
	{ "pc", 16, SH_MON_REG_IDX_PC, .acc = NULL },
	{ "sr", 22, SH_MON_REG_IDX_SR, .acc = NULL },
	{ "gbr", 18, SH_MON_REG_IDX_GBR, .acc = NULL },
	{ "vbr", 19, SH_MON_REG_IDX_VBR, .acc = NULL },
	{ "mach", 20, SH_MON_REG_IDX_MACH, .acc = NULL },
	{ "macl", 21, SH_MON_REG_IDX_MACL, .acc = NULL },
	{ "pr", 17, SH_MON_REG_IDX_PR, .acc = NULL },
	{ "tbr", 66, SH_MON_REG_IDX_TBR, .acc = NULL },
};

static const struct sh_reg_acc_info sh_regs_acc_fpul = {
	.rd_len = 1,
	.rd_seq = { 0x4552 }, /* sts.l fpul, @-r5*/
	.wr_len = 1,
	.wr_seq = { 0x4456 }, /* lds.l @r4+, fpul */
};

static const struct sh_reg_acc_info sh_regs_acc_fpscr = {
	.rd_len = 1,
	.rd_seq = { 0x4562 }, /* sts.l fpscr, @-r5 */
	.wr_len = 1,
	.wr_seq = { 0x4466 }, /* lds.l @r4+, fpscr */
};

static const struct sh_reg_info sh_regs_fs[] = {
	{ "fpul", 23, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fpul },
	{ "fpscr", 24, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fpscr },
};

static const struct sh_reg_acc_info sh_regs_acc_fr[] = {
	/*                  fmov.s frN, @r4                    fmov.s @r4, frN */
	{ .rd_len = 1, .rd_seq = { 0xF40A }, .wr_len = 1, .wr_seq = { 0xF048 } },
	{ .rd_len = 1, .rd_seq = { 0xF41A }, .wr_len = 1, .wr_seq = { 0xF148 } },
	{ .rd_len = 1, .rd_seq = { 0xF42A }, .wr_len = 1, .wr_seq = { 0xF248 } },
	{ .rd_len = 1, .rd_seq = { 0xF43A }, .wr_len = 1, .wr_seq = { 0xF348 } },
	{ .rd_len = 1, .rd_seq = { 0xF44A }, .wr_len = 1, .wr_seq = { 0xF448 } },
	{ .rd_len = 1, .rd_seq = { 0xF45A }, .wr_len = 1, .wr_seq = { 0xF548 } },
	{ .rd_len = 1, .rd_seq = { 0xF46A }, .wr_len = 1, .wr_seq = { 0xF648 } },
	{ .rd_len = 1, .rd_seq = { 0xF47A }, .wr_len = 1, .wr_seq = { 0xF748 } },
	{ .rd_len = 1, .rd_seq = { 0xF48A }, .wr_len = 1, .wr_seq = { 0xF848 } },
	{ .rd_len = 1, .rd_seq = { 0xF49A }, .wr_len = 1, .wr_seq = { 0xF948 } },
	{ .rd_len = 1, .rd_seq = { 0xF4AA }, .wr_len = 1, .wr_seq = { 0xFA48 } },
	{ .rd_len = 1, .rd_seq = { 0xF4BA }, .wr_len = 1, .wr_seq = { 0xFB48 } },
	{ .rd_len = 1, .rd_seq = { 0xF4CA }, .wr_len = 1, .wr_seq = { 0xFC48 } },
	{ .rd_len = 1, .rd_seq = { 0xF4DA }, .wr_len = 1, .wr_seq = { 0xFD48 } },
	{ .rd_len = 1, .rd_seq = { 0xF4EA }, .wr_len = 1, .wr_seq = { 0xFE48 } },
	{ .rd_len = 1, .rd_seq = { 0xF4FA }, .wr_len = 1, .wr_seq = { 0xFF48 } },
};

static const struct sh_reg_info sh_regs_fg[] = {
	{ "fr0", 25, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[0] },
	{ "fr1", 26, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[1] },
	{ "fr2", 27, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[2] },
	{ "fr3", 28, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[3] },
	{ "fr4", 29, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[4] },
	{ "fr5", 30, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[5] },
	{ "fr6", 31, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[6] },
	{ "fr7", 32, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[7] },
	{ "fr8", 33, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[8] },
	{ "fr9", 34, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[9] },
	{ "fr10", 35, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[10] },
	{ "fr11", 36, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[11] },
	{ "fr12", 37, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[12] },
	{ "fr13", 38, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[13] },
	{ "fr14", 39, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[14] },
	{ "fr15", 40, SH_MON_REG_IDX_INVALID, .acc = &sh_regs_acc_fr[15] },
};

static const struct sh_reg_group_info sh_reg_group_sh[] = {
	SH_REG_GROUP_ENTRY(sh_regs_gs),
	SH_REG_GROUP_ENTRY(sh_regs_sh2),
};

static const struct sh_reg_group_info sh_reg_group_sh2a[] = {
	SH_REG_GROUP_ENTRY(sh_regs_gs),
	SH_REG_GROUP_ENTRY(sh_regs_sh2a),
	SH_REG_GROUP_ENTRY(sh_regs_fs),
	SH_REG_GROUP_ENTRY(sh_regs_fg),
};

static const struct sh_reg_model_info sh_reg_models[] = {
	[SH_REG_MODEL_SH] = SH_REG_MODEL_ENTRY(sh_reg_group_sh),
	[SH_REG_MODEL_SH2A] = SH_REG_MODEL_ENTRY(sh_reg_group_sh2a),
	[SH_REG_MODEL_INVALID] = {},
};

static int sh_reg_get_count(struct target *target, uint32_t *count)
{
	struct sh_info *sh = target_to_sh(target);
	const enum sh_reg_model model = sh->opt.reg_model;
	size_t c = 0;

	if (model >= SH_REG_MODEL_INVALID)
		return ERROR_FAIL;

	const struct sh_reg_model_info *m = &sh_reg_models[model];

	for (size_t i = 0; i < m->len; i++) {
		c += m->groups[i].len;
	}

	*count = c;

	return ERROR_OK;
}

static const struct sh_reg_info *sh_reg_get_info(struct target *target,
						 size_t index)
{
	struct sh_info *sh = target_to_sh(target);
	const enum sh_reg_model model = sh->opt.reg_model;

	if (model >= SH_REG_MODEL_INVALID)
		return NULL;

	const struct sh_reg_model_info *m = &sh_reg_models[model];

	size_t base = 0;
	for (size_t i = 0; i < m->len; i++) {
		if (index >= base + m->groups[i].len) {
			base += m->groups[i].len;
		} else {
			return &m->groups[i].regs[index - base];
		}
	}

	return NULL;
}

int sh_reg_get(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	const struct sh_reg_acc_info *acc = ri->acc;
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

		if (!acc)
			return ERROR_FAIL;

		if (acc->rd_len == 1) {
			ret = sh_mon_exec_insn(target, acc->rd_seq[0], 0,
					       &value);
			if (ret != ERROR_OK)
				return ret;
		} else {
			value = 0x5A5ADEAD;
		}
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
	const struct sh_reg_acc_info *acc = ri->acc;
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

		if (!acc)
			return ERROR_FAIL;

		if (acc->wr_len == 1) {
			ret = sh_mon_exec_insn(target, acc->wr_seq[0], value,
					       NULL);
			if (ret != ERROR_OK)
				return ret;
		} else {
			/* TODO: Multi */
		}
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

	uint32_t arch_reg_count = 0;
	ret = sh_reg_get_count(target, &arch_reg_count);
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
		const struct sh_reg_info *ri = sh_reg_get_info(target, i);

		arch_reg_list[i].reg = ri;
		arch_reg_list[i].target = target;

		cache->reg_list[i].name = ri->name;
		cache->reg_list[i].number = ri->idx_gdb;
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