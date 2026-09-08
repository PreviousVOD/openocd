/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <helper/log.h>

#include "sh.h"
#include "sh_mon.h"
#include "sh_reg.h"

#define SH_REG_SIZE 4

#define SH_REG_ACC_SEQ_LEN 16

#define SH_REG_GROUP_ENTRY(x) {.regs = x, .len = ARRAY_SIZE(x)}
#define SH_REG_MODEL_ENTRY(x) {.groups = x, .len = ARRAY_SIZE(x)}
#define SH_REG_DIRECT_ENTRY(n, t, gdb, mon)             \
	{                                               \
		.name = n,                              \
		.type = t,                              \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_DIRECT,     \
		.acc.direct = mon,                      \
	}
#define SH_REG_INDIRECT_ENTRY(n, t, gdb, inf)           \
	{                                               \
		.name = n,                              \
		.type = t,                              \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_INDIRECT,   \
		.acc.indirect = inf,                    \
	}
#define SH_REG_BANKED_ENTRY(n, t, gdb, idx)             \
	{                                               \
		.name = n,                              \
		.type = t,                              \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_BANKED,     \
		.acc.banked = idx,                      \
	}

enum sh_reg_acc_type {
	SH_REG_ACC_TYPE_DIRECT,
	SH_REG_ACC_TYPE_INDIRECT,
	SH_REG_ACC_TYPE_BANKED,
	SH_REG_ACC_TYPE_SPECIAL,
};

struct sh_reg_acc_indirect_info {
	uint32_t rd_len;
	uint16_t rd_seq[SH_REG_ACC_SEQ_LEN];

	uint32_t wr_len;
	uint16_t wr_seq[SH_REG_ACC_SEQ_LEN];
};

struct sh_reg_acc_special_info {
	int (*get)(struct target *target, struct sh_reg_info *reg,
		uint8_t *buffer);
	const void *arg_get;

	int (*set)(struct target *target, struct sh_reg_info *reg,
		const uint8_t *buffer);
	const void *arg_set;
};

/* TODO: Mark float registers here. */
struct sh_reg_info {
	const char *name;
	enum reg_type type;
	int index_gdb;
	enum sh_reg_acc_type acc_type;
	union {
		int direct;
		const struct sh_reg_acc_indirect_info *indirect;
		int banked;
		const struct sh_reg_acc_special_info *special;
	} acc;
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
	SH_REG_DIRECT_ENTRY("r0",       REG_TYPE_UINT32,        0,      SH_MON_REG_IDX_R0),
	SH_REG_DIRECT_ENTRY("r1",       REG_TYPE_UINT32,        1,      SH_MON_REG_IDX_R1),
	SH_REG_DIRECT_ENTRY("r2",       REG_TYPE_UINT32,        2,      SH_MON_REG_IDX_R2),
	SH_REG_DIRECT_ENTRY("r3",       REG_TYPE_UINT32,        3,      SH_MON_REG_IDX_R3),
	SH_REG_DIRECT_ENTRY("r4",       REG_TYPE_UINT32,        4,      SH_MON_REG_IDX_R4),
	SH_REG_DIRECT_ENTRY("r5",       REG_TYPE_UINT32,        5,      SH_MON_REG_IDX_R5),
	SH_REG_DIRECT_ENTRY("r6",       REG_TYPE_UINT32,        6,      SH_MON_REG_IDX_R6),
	SH_REG_DIRECT_ENTRY("r7",       REG_TYPE_UINT32,        7,      SH_MON_REG_IDX_R7),
};

static const struct sh_reg_info sh_regs_sh2[] = {
	SH_REG_DIRECT_ENTRY("r8",       REG_TYPE_UINT32,        8,      SH_MON_REG_IDX_R8),
	SH_REG_DIRECT_ENTRY("r9",       REG_TYPE_UINT32,        9,      SH_MON_REG_IDX_R9),
	SH_REG_DIRECT_ENTRY("r10",      REG_TYPE_UINT32,        10,     SH_MON_REG_IDX_R10),
	SH_REG_DIRECT_ENTRY("r11",      REG_TYPE_UINT32,        11,     SH_MON_REG_IDX_R11),
	SH_REG_DIRECT_ENTRY("r12",      REG_TYPE_UINT32,        12,     SH_MON_REG_IDX_R12),
	SH_REG_DIRECT_ENTRY("r13",      REG_TYPE_UINT32,        13,     SH_MON_REG_IDX_R13),
	SH_REG_DIRECT_ENTRY("r14",      REG_TYPE_UINT32,        14,     SH_MON_REG_IDX_R14),
	SH_REG_DIRECT_ENTRY("r15",      REG_TYPE_UINT32,        15,     SH_MON_REG_IDX_R15),
	SH_REG_DIRECT_ENTRY("pc",       REG_TYPE_UINT32,        16,     SH_MON_REG_IDX_PC),
	SH_REG_DIRECT_ENTRY("sr",       REG_TYPE_UINT32,        22,     SH_MON_REG_IDX_SR),
	SH_REG_DIRECT_ENTRY("gbr",      REG_TYPE_UINT32,        18,     SH_MON_REG_IDX_GBR),
	SH_REG_DIRECT_ENTRY("vbr",      REG_TYPE_UINT32,        19,     SH_MON_REG_IDX_VBR),
	SH_REG_DIRECT_ENTRY("mach",     REG_TYPE_UINT32,        20,     SH_MON_REG_IDX_MACH),
	SH_REG_DIRECT_ENTRY("macl",     REG_TYPE_UINT32,        21,     SH_MON_REG_IDX_MACL),
	SH_REG_DIRECT_ENTRY("pr",       REG_TYPE_UINT32,        17,     SH_MON_REG_IDX_PR),
};

static const struct sh_reg_info sh_regs_sh2a[] = {
	SH_REG_DIRECT_ENTRY("r8",	REG_TYPE_UINT32,	8,	SH_MON_REG_IDX_R8),
	SH_REG_DIRECT_ENTRY("r9",	REG_TYPE_UINT32,	9,	SH_MON_REG_IDX_R9),
	SH_REG_DIRECT_ENTRY("r10",	REG_TYPE_UINT32,	10,	SH_MON_REG_IDX_R10),
	SH_REG_DIRECT_ENTRY("r11",	REG_TYPE_UINT32,	11,	SH_MON_REG_IDX_R11),
	SH_REG_DIRECT_ENTRY("r12",	REG_TYPE_UINT32,	12,	SH_MON_REG_IDX_R12),
	SH_REG_DIRECT_ENTRY("r13",	REG_TYPE_UINT32,	13,	SH_MON_REG_IDX_R13),
	SH_REG_DIRECT_ENTRY("r14",	REG_TYPE_UINT32,	14,	SH_MON_REG_IDX_R14),
	SH_REG_DIRECT_ENTRY("r15",	REG_TYPE_UINT32,	15,	SH_MON_REG_IDX_R15),
	SH_REG_DIRECT_ENTRY("pc",	REG_TYPE_UINT32,	16,	SH_MON_REG_IDX_PC),
	SH_REG_DIRECT_ENTRY("pr",	REG_TYPE_UINT32,	17,	SH_MON_REG_IDX_PR),
	SH_REG_DIRECT_ENTRY("gbr",	REG_TYPE_UINT32,	18,	SH_MON_REG_IDX_GBR),
	SH_REG_DIRECT_ENTRY("vbr",	REG_TYPE_UINT32,	19,	SH_MON_REG_IDX_VBR),
	SH_REG_DIRECT_ENTRY("mach",	REG_TYPE_UINT32,	20,	SH_MON_REG_IDX_MACH),
	SH_REG_DIRECT_ENTRY("macl",	REG_TYPE_UINT32,	21,	SH_MON_REG_IDX_MACL),
	SH_REG_DIRECT_ENTRY("sr",	REG_TYPE_UINT32,	22,	SH_MON_REG_IDX_SR),
	SH_REG_DIRECT_ENTRY("tbr",	REG_TYPE_UINT32,	66,	SH_MON_REG_IDX_TBR),
};

static const struct sh_reg_acc_indirect_info sh_regs_acc_fs[] = {
	/*              sts.l fpul, @-r5                lds.l @r4+, fpul */
	{.rd_len = 1, .rd_seq = {0x4552}, .wr_len = 1, .wr_seq = {0x4456}},
	/*            sts.l fpscr, @-r5                lds.l @r4+, fpscr */
	{.rd_len = 1, .rd_seq = {0x4562}, .wr_len = 1, .wr_seq = {0x4466}},
};

static const struct sh_reg_info sh_regs_fs[] = {
	SH_REG_INDIRECT_ENTRY("fpul", REG_TYPE_UINT32, 23, &sh_regs_acc_fs[0]),
	SH_REG_INDIRECT_ENTRY("fpscr", REG_TYPE_UINT32, 24, &sh_regs_acc_fs[1]),
};

static const struct sh_reg_acc_indirect_info sh_regs_acc_fg[] = {
	/*              fmov.s frN, @r4                  fmov.s @r4, frN */
	{.rd_len = 1, .rd_seq = {0xF40A}, .wr_len = 1, .wr_seq = {0xF048}},
	{.rd_len = 1, .rd_seq = {0xF41A}, .wr_len = 1, .wr_seq = {0xF148}},
	{.rd_len = 1, .rd_seq = {0xF42A}, .wr_len = 1, .wr_seq = {0xF248}},
	{.rd_len = 1, .rd_seq = {0xF43A}, .wr_len = 1, .wr_seq = {0xF348}},
	{.rd_len = 1, .rd_seq = {0xF44A}, .wr_len = 1, .wr_seq = {0xF448}},
	{.rd_len = 1, .rd_seq = {0xF45A}, .wr_len = 1, .wr_seq = {0xF548}},
	{.rd_len = 1, .rd_seq = {0xF46A}, .wr_len = 1, .wr_seq = {0xF648}},
	{.rd_len = 1, .rd_seq = {0xF47A}, .wr_len = 1, .wr_seq = {0xF748}},
	{.rd_len = 1, .rd_seq = {0xF48A}, .wr_len = 1, .wr_seq = {0xF848}},
	{.rd_len = 1, .rd_seq = {0xF49A}, .wr_len = 1, .wr_seq = {0xF948}},
	{.rd_len = 1, .rd_seq = {0xF4AA}, .wr_len = 1, .wr_seq = {0xFA48}},
	{.rd_len = 1, .rd_seq = {0xF4BA}, .wr_len = 1, .wr_seq = {0xFB48}},
	{.rd_len = 1, .rd_seq = {0xF4CA}, .wr_len = 1, .wr_seq = {0xFC48}},
	{.rd_len = 1, .rd_seq = {0xF4DA}, .wr_len = 1, .wr_seq = {0xFD48}},
	{.rd_len = 1, .rd_seq = {0xF4EA}, .wr_len = 1, .wr_seq = {0xFE48}},
	{.rd_len = 1, .rd_seq = {0xF4FA}, .wr_len = 1, .wr_seq = {0xFF48}},
};

static const struct sh_reg_info sh_regs_fg[] = {
	SH_REG_INDIRECT_ENTRY("fr0",	REG_TYPE_IEEE_SINGLE,	25,	&sh_regs_acc_fg[0]),
	SH_REG_INDIRECT_ENTRY("fr1",	REG_TYPE_IEEE_SINGLE,	26,	&sh_regs_acc_fg[1]),
	SH_REG_INDIRECT_ENTRY("fr2",	REG_TYPE_IEEE_SINGLE,	27,	&sh_regs_acc_fg[2]),
	SH_REG_INDIRECT_ENTRY("fr3",	REG_TYPE_IEEE_SINGLE,	28,	&sh_regs_acc_fg[3]),
	SH_REG_INDIRECT_ENTRY("fr4",	REG_TYPE_IEEE_SINGLE,	29,	&sh_regs_acc_fg[4]),
	SH_REG_INDIRECT_ENTRY("fr5",	REG_TYPE_IEEE_SINGLE,	30,	&sh_regs_acc_fg[5]),
	SH_REG_INDIRECT_ENTRY("fr6",	REG_TYPE_IEEE_SINGLE,	31,	&sh_regs_acc_fg[6]),
	SH_REG_INDIRECT_ENTRY("fr7",	REG_TYPE_IEEE_SINGLE,	32,	&sh_regs_acc_fg[7]),
	SH_REG_INDIRECT_ENTRY("fr8",	REG_TYPE_IEEE_SINGLE,	33,	&sh_regs_acc_fg[8]),
	SH_REG_INDIRECT_ENTRY("fr9",	REG_TYPE_IEEE_SINGLE,	34,	&sh_regs_acc_fg[9]),
	SH_REG_INDIRECT_ENTRY("fr10",	REG_TYPE_IEEE_SINGLE,	35,	&sh_regs_acc_fg[10]),
	SH_REG_INDIRECT_ENTRY("fr11",	REG_TYPE_IEEE_SINGLE,	36,	&sh_regs_acc_fg[11]),
	SH_REG_INDIRECT_ENTRY("fr12",	REG_TYPE_IEEE_SINGLE,	37,	&sh_regs_acc_fg[12]),
	SH_REG_INDIRECT_ENTRY("fr13",	REG_TYPE_IEEE_SINGLE,	38,	&sh_regs_acc_fg[13]),
	SH_REG_INDIRECT_ENTRY("fr14",	REG_TYPE_IEEE_SINGLE,	39,	&sh_regs_acc_fg[14]),
	SH_REG_INDIRECT_ENTRY("fr15",	REG_TYPE_IEEE_SINGLE,	40,	&sh_regs_acc_fg[15]),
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
	[SH_REG_MODEL_SH]	= SH_REG_MODEL_ENTRY(sh_reg_group_sh),
	[SH_REG_MODEL_SH2A]	= SH_REG_MODEL_ENTRY(sh_reg_group_sh2a),
	[SH_REG_MODEL_INVALID]	= {},
};

static int sh_reg_get_count(struct target *target, uint32_t *count)
{
	struct sh_info *sh = target_to_sh(target);
	const enum sh_reg_model model = sh->opt.reg_model;
	int c = 0;

	if (model >= SH_REG_MODEL_INVALID)
		return ERROR_FAIL;

	const struct sh_reg_model_info *m = &sh_reg_models[model];

	for (size_t i = 0; i < m->len; i++){
		const struct sh_reg_group_info *g = &m->groups[i];
		for (size_t j = 0; j < g->len; j++){
			const struct sh_reg_info *r = &g->regs[j];
			if (r->index_gdb > c)
				c = r->index_gdb;
		}
	}

	*count = c + 1;

	return ERROR_OK;
}

static const struct sh_reg_info *sh_reg_get_info(struct target *target, int index)
{
	struct sh_info *sh = target_to_sh(target);
	const enum sh_reg_model model = sh->opt.reg_model;

	if (model >= SH_REG_MODEL_INVALID)
		return NULL;

	const struct sh_reg_model_info *m = &sh_reg_models[model];

	for (size_t i = 0; i < m->len; i++){
		const struct sh_reg_group_info *g = &m->groups[i];
		for (size_t j = 0; j < g->len; j++){
			const struct sh_reg_info *r = &g->regs[j];
			if (r->index_gdb == index)
				return r;
		}
	}

	return NULL;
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

	switch (ri->acc_type){
		case SH_REG_ACC_TYPE_DIRECT:
		{
			LOG_TARGET_DEBUG(target, "direct reg read, %" PRIu32, ri->acc.direct);

			ret = sh_mon_read_core_reg(target, ri->acc.direct, &value);
			if (ret != ERROR_OK)
				return ret;
			break;
		}
		case SH_REG_ACC_TYPE_INDIRECT:
		{
			const struct sh_reg_acc_indirect_info *acc = ri->acc.indirect;

			LOG_TARGET_DEBUG(target, "indirect reg read, %" PRIu32, ri->index_gdb);

			if (!acc)
				return ERROR_FAIL;

			if (acc->rd_len == 1){
				ret = sh_mon_exec_insn(target, acc->rd_seq[0], 0, &value);
				if (ret != ERROR_OK)
					return ret;
			} else {
				/* TODO: Multi */
				value = 0x5A5ADEAD;
			}

			break;
		}
		case SH_REG_ACC_TYPE_SPECIAL:
		{
			LOG_TARGET_DEBUG(target, "banked reg read, %" PRIu32, ri->index_gdb);

			/* TODO: Add special register read */
			value = 0xBBBBAAAA;

			break;
		}

		default:
			return ERROR_FAIL;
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

	switch (ri->acc_type){
		case SH_REG_ACC_TYPE_DIRECT:
		{
			LOG_TARGET_DEBUG(target, "direct reg write, %" PRIu32, ri->acc.direct);

			ret = sh_mon_write_core_reg(target, ri->acc.direct, value);
			if (ret != ERROR_OK)
				return ret;
			break;
		}
		case SH_REG_ACC_TYPE_INDIRECT:
		{
			const struct sh_reg_acc_indirect_info *acc = ri->acc.indirect;

			LOG_TARGET_DEBUG(target, "indirect reg write, %" PRIu32, ri->index_gdb);

			if (!acc)
				return ERROR_FAIL;

			if (acc->wr_len == 1){
				ret = sh_mon_exec_insn(target, acc->wr_seq[0], value,
						NULL);
				if (ret != ERROR_OK)
					return ret;
			} else {
				/* TODO: Multi */
			}

			break;
		}
		case SH_REG_ACC_TYPE_SPECIAL:
		{
			LOG_TARGET_DEBUG(target, "banked reg write, %" PRIu32, ri->index_gdb);
			/* TODO: Add banked register write */

			break;
		}

		default:
			return ERROR_FAIL;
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
	if (ret != ERROR_OK){
		free(cache);
		return ret;
	}

	struct sh_reg *arch_reg_list =
		calloc(arch_reg_count, sizeof(struct sh_reg));
	if (!arch_reg_list){
		free(cache);

		return ERROR_FAIL;
	}

	cache->num_regs = arch_reg_count;
	cache->reg_list = calloc(arch_reg_count, sizeof(struct reg));
	if (!cache->reg_list){
		free(arch_reg_list);
		free(cache);

		return ERROR_FAIL;
	}

	/* TODO: Total size will be wrong if we add double registers. */
	uint8_t *reg_values = calloc(arch_reg_count, SH_REG_SIZE);
	if (!reg_values){
		free(arch_reg_list);
		free(cache->reg_list);
		free(cache);

		return ERROR_FAIL;
	}

	for (unsigned int i = 0; i < cache->num_regs; i++){
		const struct sh_reg_info *ri = sh_reg_get_info(target, i);
		struct sh_reg *ar = &arch_reg_list[i];
		struct reg *r = &cache->reg_list[i];

		ar->target = target;
		ar->reg = ri;

		if (ri == NULL)
			r->exist = false;
		else {
			ar->data_type.type = ri->type;

			r->name = ri->name;
			r->number = ri->index_gdb;
			r->size = sh_reg_type_to_size(target, ri->type);
			r->reg_data_type = &ar->data_type;
			r->value = &reg_values[i * 4];
			r->exist = true;
			r->type = &sh_reg_type;
			r->arch_info = ar;
			r->dirty = false;
			r->valid = false;
		}
	}

	sh->reg_cache = cache;
	sh->reg_arch = arch_reg_list;
	sh->reg_arch_len = arch_reg_count;

	*p_cache = cache;

	LOG_TARGET_DEBUG(target,
		"reg cache cpu=%" PRIu32 ", count=%" PRIu32,
		sh->opt.reg_model,
		arch_reg_count);

	return 0;
}
