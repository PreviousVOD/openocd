/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/log.h>

#include "sh.h"
#include "sh_mem.h"
#include "sh_mon.h"
#include "sh_reg.h"

#define SH_REG_SIZE 4

#define SH_REG_ACC_SEQ_LEN 16

#define SH_REG_SR_MD_MASK (1U << 30U)
#define SH_REG_SR_RB_MASK (1U << 29U)

/*
 * sts fpscr, r2
 * mov #0x10, r1
 * shll16 r1
 * not r1, r1
 * and r2, r1
 * lds r1, fpscr
 * fmov.s frN, @r4 [OR] fmov.s @r4, frN
 * lds r2, fpscr
 */
#define SH_REG_INDIRECT_ACC_SEQ_FG(in)          \
	{                                       \
		0x026A, 0xE110, 0x4128, 0x6117, \
		0x2129, 0x416A, in, 0x426A,     \
	}
#define SH_REG_INDIRECT_ACC_SEQ_FG_LEN 8
#define SH_REG_INDIRECT_ACC_ENTRY_FG(rd, wr)              \
	{                                                 \
		.rd_len = SH_REG_INDIRECT_ACC_SEQ_FG_LEN, \
		.rd_seq = SH_REG_INDIRECT_ACC_SEQ_FG(rd), \
		.wr_len = SH_REG_INDIRECT_ACC_SEQ_FG_LEN, \
		.wr_seq = SH_REG_INDIRECT_ACC_SEQ_FG(wr)  \
	}

#define SH_REG_GROUP_ENTRY(x)                   \
	{                                       \
		.regs = x,                      \
		.regs_len = ARRAY_SIZE(x)       \
	}

#define SH_REG_MODEL_ENTRY(x)                   \
	{                                       \
		.groups = x,                    \
		.groups_len = ARRAY_SIZE(x)     \
	}

#define SH_REG_DIRECT_ENTRY(n, c, t, gdb, mon)          \
	{                                               \
		.name = n,                              \
		.class = REG_CLASS_ ## c,               \
		.type = REG_TYPE_ ## t,                 \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_DIRECT,     \
		.acc.direct = mon,                      \
	}
#define SH_REG_INDIRECT_ENTRY(n, c, t, gdb, inf)        \
	{                                               \
		.name = n,                              \
		.class = REG_CLASS_ ## c,               \
		.type = REG_TYPE_ ## t,                 \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_INDIRECT,   \
		.acc.indirect = inf,                    \
	}

#define SH_REG_BANKED_ENTRY(n, c, t, gdb, idx)          \
	{                                               \
		.name = n,                              \
		.class = REG_CLASS_ ## c,               \
		.type = REG_TYPE_ ## t,                 \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_BANKED,     \
		.acc.banked = idx,                      \
	}

#define SH_REG_BANKED_DSP_ENTRY(n, c, t, gdb, idx)      \
	{                                               \
		.name = n,                              \
		.class = REG_CLASS_ ## c,               \
		.type = REG_TYPE_ ## t,                 \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_BANKED_DSP, \
		.acc.banked = idx,                      \
	}

#define SH_REG_BANKED_2A_ENTRY(n, c, t, gdb, idx)       \
	{                                               \
		.name = n,                              \
		.class = REG_CLASS_ ## c,               \
		.type = REG_TYPE_ ## t,                 \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_BANKED_2A,  \
		.acc.banked = idx,                      \
	}

#define SH_REG_MAPPED_ENTRY(n, c, t, gdb, adr, sz)      \
	{                                               \
		.name = n,                              \
		.class = REG_CLASS_ ## c,               \
		.type = REG_TYPE_ ## t,                 \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_MAPPED,     \
		.acc.mapped.addr = adr,                 \
		.acc.mapped.size = sz,                  \
	}

#define SH_REG_SPECIAL_ENTRY(n, c, t, gdb, inf)         \
	{                                               \
		.name = n,                              \
		.class = REG_CLASS_ ## c,               \
		.type = REG_TYPE_ ## t,                 \
		.index_gdb = gdb,                       \
		.acc_type = SH_REG_ACC_TYPE_SPECIAL,    \
		.acc.special = inf,                     \
	}

enum sh_reg_acc_type {
	SH_REG_ACC_TYPE_DIRECT,
	SH_REG_ACC_TYPE_INDIRECT,
	SH_REG_ACC_TYPE_BANKED,
	SH_REG_ACC_TYPE_BANKED_DSP,
	SH_REG_ACC_TYPE_BANKED_2A,
	SH_REG_ACC_TYPE_MAPPED,
	SH_REG_ACC_TYPE_SPECIAL,
};

struct sh_reg_acc_indirect_info {
	uint32_t rd_len;
	uint16_t rd_seq[SH_REG_ACC_SEQ_LEN];

	uint32_t wr_len;
	uint16_t wr_seq[SH_REG_ACC_SEQ_LEN];
};

struct sh_reg_acc_mapped_info {
	uint32_t addr;
	uint8_t size;
};

struct sh_reg_acc_special_info {
	int (*get)(struct reg *reg);
	int (*set)(struct reg *reg, uint8_t *buf);
};

/* TODO: Mark float registers here. */
struct sh_reg_info {
	const char *name;
	enum target_register_class class;
	enum reg_type type;
	int index_gdb;
	enum sh_reg_acc_type acc_type;
	union {
		int direct;
		const struct sh_reg_acc_indirect_info *indirect;
		int banked;
		struct sh_reg_acc_mapped_info mapped;
		const struct sh_reg_acc_special_info *special;
	} acc;
};

struct sh_reg_group_info {
	const struct sh_reg_info *regs;
	size_t regs_len;
};

struct sh_reg_model_info {
	const struct sh_reg_group_info *groups;
	size_t groups_len;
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

enum {
	SH_BANKED_REG_IDX_R0 = 0,
	SH_BANKED_REG_IDX_R1,
	SH_BANKED_REG_IDX_R2,
	SH_BANKED_REG_IDX_R3,
	SH_BANKED_REG_IDX_R4,
	SH_BANKED_REG_IDX_R5,
	SH_BANKED_REG_IDX_R6,
	SH_BANKED_REG_IDX_R7,
	SH_BANKED_REG_IDX_R8,
	SH_BANKED_REG_IDX_R9,
	SH_BANKED_REG_IDX_R10,
	SH_BANKED_REG_IDX_R11,
	SH_BANKED_REG_IDX_R12,
	SH_BANKED_REG_IDX_R13,
	SH_BANKED_REG_IDX_R14,
	SH_BANKED_REG_IDX_MACH,
	SH_BANKED_REG_IDX_IVN,
	SH_BANKED_REG_IDX_PR,
	SH_BANKED_REG_IDX_GBR,
	SH_BANKED_REG_IDX_MACL,
	SH_BANKED_REG_IDX_BN = -1,
};

static int sh_reg_sh3_sr_acc_get(struct reg *reg);
static int sh_reg_sh3_sr_acc_set(struct reg *reg, uint8_t *buf);

static const struct sh_reg_info sh_regs_gs[] = {
	SH_REG_DIRECT_ENTRY("r0", GENERAL, UINT32, 0, SH_MON_REG_IDX_R0),
	SH_REG_DIRECT_ENTRY("r1", GENERAL, UINT32, 1, SH_MON_REG_IDX_R1),
	SH_REG_DIRECT_ENTRY("r2", GENERAL, UINT32, 2, SH_MON_REG_IDX_R2),
	SH_REG_DIRECT_ENTRY("r3", GENERAL, UINT32, 3, SH_MON_REG_IDX_R3),
	SH_REG_DIRECT_ENTRY("r4", GENERAL, UINT32, 4, SH_MON_REG_IDX_R4),
	SH_REG_DIRECT_ENTRY("r5", GENERAL, UINT32, 5, SH_MON_REG_IDX_R5),
	SH_REG_DIRECT_ENTRY("r6", GENERAL, UINT32, 6, SH_MON_REG_IDX_R6),
	SH_REG_DIRECT_ENTRY("r7", GENERAL, UINT32, 7, SH_MON_REG_IDX_R7),
};

static const struct sh_reg_info sh_regs_gs_sh3[] = {
	SH_REG_BANKED_ENTRY("r0", GENERAL, UINT32, 0, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R0),
	SH_REG_BANKED_ENTRY("r1", GENERAL, UINT32, 1, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R1),
	SH_REG_BANKED_ENTRY("r2", GENERAL, UINT32, 2, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R2),
	SH_REG_BANKED_ENTRY("r3", GENERAL, UINT32, 3, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R3),
	SH_REG_BANKED_ENTRY("r4", GENERAL, UINT32, 4, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R4),
	SH_REG_BANKED_ENTRY("r5", GENERAL, UINT32, 5, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R5),
	SH_REG_BANKED_ENTRY("r6", GENERAL, UINT32, 6, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R6),
	SH_REG_BANKED_ENTRY("r7", GENERAL, UINT32, 7, SH_REG_SR_MD_MASK | SH_MON_REG_IDX_R7),
};

static const struct sh_reg_info sh_regs_sh2[] = {
	SH_REG_DIRECT_ENTRY("r8",   GENERAL, UINT32, 8,  SH_MON_REG_IDX_R8),
	SH_REG_DIRECT_ENTRY("r9",   GENERAL, UINT32, 9,  SH_MON_REG_IDX_R9),
	SH_REG_DIRECT_ENTRY("r10",  GENERAL, UINT32, 10, SH_MON_REG_IDX_R10),
	SH_REG_DIRECT_ENTRY("r11",  GENERAL, UINT32, 11, SH_MON_REG_IDX_R11),
	SH_REG_DIRECT_ENTRY("r12",  GENERAL, UINT32, 12, SH_MON_REG_IDX_R12),
	SH_REG_DIRECT_ENTRY("r13",  GENERAL, UINT32, 13, SH_MON_REG_IDX_R13),
	SH_REG_DIRECT_ENTRY("r14",  GENERAL, UINT32, 14, SH_MON_REG_IDX_R14),
	SH_REG_DIRECT_ENTRY("r15",  GENERAL, UINT32, 15, SH_MON_REG_IDX_R15),
	SH_REG_DIRECT_ENTRY("pc",   GENERAL, UINT32, 16, SH_MON_REG_IDX_PC),
	SH_REG_DIRECT_ENTRY("gbr",  GENERAL, UINT32, 18, SH_MON_REG_IDX_GBR),
	SH_REG_DIRECT_ENTRY("vbr",  GENERAL, UINT32, 19, SH_MON_REG_IDX_VBR),
	SH_REG_DIRECT_ENTRY("mach", GENERAL, UINT32, 20, SH_MON_REG_IDX_MACH),
	SH_REG_DIRECT_ENTRY("macl", GENERAL, UINT32, 21, SH_MON_REG_IDX_MACL),
	SH_REG_DIRECT_ENTRY("pr",   GENERAL, UINT32, 17, SH_MON_REG_IDX_PR),
};

static const struct sh_reg_info sh_regs_sh2_sr[] = {
	SH_REG_DIRECT_ENTRY("sr",   GENERAL, UINT32, 22, SH_MON_REG_IDX_SR),
};

static const struct sh_reg_acc_special_info sh_regs_sh3_sr_acc_info = {
	.get = sh_reg_sh3_sr_acc_get,
	.set = sh_reg_sh3_sr_acc_set,
};

static const struct sh_reg_info sh_regs_sh3_sr[] = {
	SH_REG_SPECIAL_ENTRY("sr",  GENERAL, UINT32, 22, &sh_regs_sh3_sr_acc_info),
};

static const struct sh_reg_info sh_regs_sh2a[] = {
	SH_REG_DIRECT_ENTRY("r8",   GENERAL, UINT32, 8,  SH_MON_REG_IDX_R8),
	SH_REG_DIRECT_ENTRY("r9",   GENERAL, UINT32, 9,  SH_MON_REG_IDX_R9),
	SH_REG_DIRECT_ENTRY("r10",  GENERAL, UINT32, 10, SH_MON_REG_IDX_R10),
	SH_REG_DIRECT_ENTRY("r11",  GENERAL, UINT32, 11, SH_MON_REG_IDX_R11),
	SH_REG_DIRECT_ENTRY("r12",  GENERAL, UINT32, 12, SH_MON_REG_IDX_R12),
	SH_REG_DIRECT_ENTRY("r13",  GENERAL, UINT32, 13, SH_MON_REG_IDX_R13),
	SH_REG_DIRECT_ENTRY("r14",  GENERAL, UINT32, 14, SH_MON_REG_IDX_R14),
	SH_REG_DIRECT_ENTRY("r15",  GENERAL, UINT32, 15, SH_MON_REG_IDX_R15),
	SH_REG_DIRECT_ENTRY("pc",   GENERAL, UINT32, 16, SH_MON_REG_IDX_PC),
	SH_REG_DIRECT_ENTRY("pr",   GENERAL, UINT32, 17, SH_MON_REG_IDX_PR),
	SH_REG_DIRECT_ENTRY("gbr",  GENERAL, UINT32, 18, SH_MON_REG_IDX_GBR),
	SH_REG_DIRECT_ENTRY("vbr",  GENERAL, UINT32, 19, SH_MON_REG_IDX_VBR),
	SH_REG_DIRECT_ENTRY("mach", GENERAL, UINT32, 20, SH_MON_REG_IDX_MACH),
	SH_REG_DIRECT_ENTRY("macl", GENERAL, UINT32, 21, SH_MON_REG_IDX_MACL),
	SH_REG_DIRECT_ENTRY("sr",   GENERAL, UINT32, 22, SH_MON_REG_IDX_SR),
	SH_REG_DIRECT_ENTRY("tbr",  ALL,     UINT32, 66, SH_MON_REG_IDX_TBR),
};

static const struct sh_reg_info sh_regs_banked_sh2a[] = {
	SH_REG_BANKED_2A_ENTRY("r0b",   ALL, UINT32, 43, SH_BANKED_REG_IDX_R0),
	SH_REG_BANKED_2A_ENTRY("r1b",   ALL, UINT32, 44, SH_BANKED_REG_IDX_R1),
	SH_REG_BANKED_2A_ENTRY("r2b",   ALL, UINT32, 45, SH_BANKED_REG_IDX_R2),
	SH_REG_BANKED_2A_ENTRY("r3b",   ALL, UINT32, 46, SH_BANKED_REG_IDX_R3),
	SH_REG_BANKED_2A_ENTRY("r4b",   ALL, UINT32, 47, SH_BANKED_REG_IDX_R4),
	SH_REG_BANKED_2A_ENTRY("r5b",   ALL, UINT32, 48, SH_BANKED_REG_IDX_R5),
	SH_REG_BANKED_2A_ENTRY("r6b",   ALL, UINT32, 49, SH_BANKED_REG_IDX_R6),
	SH_REG_BANKED_2A_ENTRY("r7b",   ALL, UINT32, 50, SH_BANKED_REG_IDX_R7),
	SH_REG_BANKED_2A_ENTRY("r8b",   ALL, UINT32, 51, SH_BANKED_REG_IDX_R8),
	SH_REG_BANKED_2A_ENTRY("r9b",   ALL, UINT32, 52, SH_BANKED_REG_IDX_R9),
	SH_REG_BANKED_2A_ENTRY("r10b",  ALL, UINT32, 53, SH_BANKED_REG_IDX_R10),
	SH_REG_BANKED_2A_ENTRY("r11b",  ALL, UINT32, 54, SH_BANKED_REG_IDX_R11),
	SH_REG_BANKED_2A_ENTRY("r12b",  ALL, UINT32, 55, SH_BANKED_REG_IDX_R12),
	SH_REG_BANKED_2A_ENTRY("r13b",  ALL, UINT32, 56, SH_BANKED_REG_IDX_R13),
	SH_REG_BANKED_2A_ENTRY("r14b",  ALL, UINT32, 57, SH_BANKED_REG_IDX_R14),
	SH_REG_BANKED_2A_ENTRY("machb", ALL, UINT32, 58, SH_BANKED_REG_IDX_MACH),
	SH_REG_BANKED_2A_ENTRY("ivnb",  ALL, UINT32, 59, SH_BANKED_REG_IDX_IVN),
	SH_REG_BANKED_2A_ENTRY("prb",   ALL, UINT32, 60, SH_BANKED_REG_IDX_PR),
	SH_REG_BANKED_2A_ENTRY("gbrb",  ALL, UINT32, 61, SH_BANKED_REG_IDX_GBR),
	SH_REG_BANKED_2A_ENTRY("maclb", ALL, UINT32, 62, SH_BANKED_REG_IDX_MACL),
	SH_REG_BANKED_2A_ENTRY("bn",    ALL, UINT32, 63, SH_BANKED_REG_IDX_BN),
};

static const struct sh_reg_info sh_regs_bc_sh2a[] = {
	SH_REG_MAPPED_ENTRY("ibcr", ALL, UINT32, 64, 0xFFFE080C, 2),
	SH_REG_MAPPED_ENTRY("ibnr", ALL, UINT32, 65, 0xFFFE080E, 2),
};

static const struct sh_reg_info sh_regs_banked_sh3[] = {
	SH_REG_BANKED_ENTRY("r0b0",   ALL, UINT32, 43, SH_BANKED_REG_IDX_R0),
	SH_REG_BANKED_ENTRY("r1b0",   ALL, UINT32, 44, SH_BANKED_REG_IDX_R1),
	SH_REG_BANKED_ENTRY("r2b0",   ALL, UINT32, 45, SH_BANKED_REG_IDX_R2),
	SH_REG_BANKED_ENTRY("r3b0",   ALL, UINT32, 46, SH_BANKED_REG_IDX_R3),
	SH_REG_BANKED_ENTRY("r4b0",   ALL, UINT32, 47, SH_BANKED_REG_IDX_R4),
	SH_REG_BANKED_ENTRY("r5b0",   ALL, UINT32, 48, SH_BANKED_REG_IDX_R5),
	SH_REG_BANKED_ENTRY("r6b0",   ALL, UINT32, 49, SH_BANKED_REG_IDX_R6),
	SH_REG_BANKED_ENTRY("r7b0",   ALL, UINT32, 50, SH_BANKED_REG_IDX_R7),
	SH_REG_BANKED_ENTRY("r0b1",   ALL, UINT32, 51, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R0),
	SH_REG_BANKED_ENTRY("r1b1",   ALL, UINT32, 52, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R1),
	SH_REG_BANKED_ENTRY("r2b1",   ALL, UINT32, 53, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R2),
	SH_REG_BANKED_ENTRY("r3b1",   ALL, UINT32, 54, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R3),
	SH_REG_BANKED_ENTRY("r4b1",   ALL, UINT32, 55, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R4),
	SH_REG_BANKED_ENTRY("r5b1",   ALL, UINT32, 56, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R5),
	SH_REG_BANKED_ENTRY("r6b1",   ALL, UINT32, 57, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R6),
	SH_REG_BANKED_ENTRY("r7b1",   ALL, UINT32, 58, SH_REG_SR_RB_MASK | SH_BANKED_REG_IDX_R7),
};

static const struct sh_reg_acc_indirect_info sh_regs_acc_fs[] = {
	/*              sts.l fpul, @-r5                lds.l @r4+, fpul */
	{.rd_len = 1, .rd_seq = {0x4552}, .wr_len = 1, .wr_seq = {0x4456}},
	/*            sts.l fpscr, @-r5                lds.l @r4+, fpscr */
	{.rd_len = 1, .rd_seq = {0x4562}, .wr_len = 1, .wr_seq = {0x4466}},
};

static const struct sh_reg_info sh_regs_fs[] = {
	SH_REG_INDIRECT_ENTRY("fpul",   GENERAL,        UINT32, 23,     &sh_regs_acc_fs[0]),
	SH_REG_INDIRECT_ENTRY("fpscr",  GENERAL,        UINT32, 24,     &sh_regs_acc_fs[1]),
};

static const struct sh_reg_acc_indirect_info sh_regs_acc_fg[] = {
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF40A, 0xF048),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF41A, 0xF148),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF42A, 0xF248),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF43A, 0xF348),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF44A, 0xF448),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF45A, 0xF548),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF46A, 0xF648),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF47A, 0xF748),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF48A, 0xF848),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF49A, 0xF948),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF4AA, 0xFA48),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF4BA, 0xFB48),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF4CA, 0xFC48),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF4DA, 0xFD48),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF4EA, 0xFE48),
	SH_REG_INDIRECT_ACC_ENTRY_FG(0xF4FA, 0xFF48),
};

static const struct sh_reg_info sh_regs_fg[] = {
	SH_REG_INDIRECT_ENTRY("fr0",  ALL, IEEE_SINGLE, 25, &sh_regs_acc_fg[0]),
	SH_REG_INDIRECT_ENTRY("fr1",  ALL, IEEE_SINGLE, 26, &sh_regs_acc_fg[1]),
	SH_REG_INDIRECT_ENTRY("fr2",  ALL, IEEE_SINGLE, 27, &sh_regs_acc_fg[2]),
	SH_REG_INDIRECT_ENTRY("fr3",  ALL, IEEE_SINGLE, 28, &sh_regs_acc_fg[3]),
	SH_REG_INDIRECT_ENTRY("fr4",  ALL, IEEE_SINGLE, 29, &sh_regs_acc_fg[4]),
	SH_REG_INDIRECT_ENTRY("fr5",  ALL, IEEE_SINGLE, 30, &sh_regs_acc_fg[5]),
	SH_REG_INDIRECT_ENTRY("fr6",  ALL, IEEE_SINGLE, 31, &sh_regs_acc_fg[6]),
	SH_REG_INDIRECT_ENTRY("fr7",  ALL, IEEE_SINGLE, 32, &sh_regs_acc_fg[7]),
	SH_REG_INDIRECT_ENTRY("fr8",  ALL, IEEE_SINGLE, 33, &sh_regs_acc_fg[8]),
	SH_REG_INDIRECT_ENTRY("fr9",  ALL, IEEE_SINGLE, 34, &sh_regs_acc_fg[9]),
	SH_REG_INDIRECT_ENTRY("fr10", ALL, IEEE_SINGLE, 35, &sh_regs_acc_fg[10]),
	SH_REG_INDIRECT_ENTRY("fr11", ALL, IEEE_SINGLE, 36, &sh_regs_acc_fg[11]),
	SH_REG_INDIRECT_ENTRY("fr12", ALL, IEEE_SINGLE, 37, &sh_regs_acc_fg[12]),
	SH_REG_INDIRECT_ENTRY("fr13", ALL, IEEE_SINGLE, 38, &sh_regs_acc_fg[13]),
	SH_REG_INDIRECT_ENTRY("fr14", ALL, IEEE_SINGLE, 39, &sh_regs_acc_fg[14]),
	SH_REG_INDIRECT_ENTRY("fr15", ALL, IEEE_SINGLE, 40, &sh_regs_acc_fg[15]),
};

static const struct sh_reg_acc_indirect_info sh_regs_acc_sh3[] = {
	{.rd_len = 1, .rd_seq = {0x4533}, .wr_len = 1, .wr_seq = {0x4437}},
	{.rd_len = 1, .rd_seq = {0x4543}, .wr_len = 1, .wr_seq = {0x4447}},
};

static const struct sh_reg_info sh_regs_sh3[] = {
	SH_REG_INDIRECT_ENTRY("ssr", ALL, UINT32, 41, &sh_regs_acc_sh3[0]),
	SH_REG_INDIRECT_ENTRY("spc", ALL, UINT32, 42, &sh_regs_acc_sh3[1]),
};

static const struct sh_reg_group_info sh_reg_group_sh[] = {
	SH_REG_GROUP_ENTRY(sh_regs_gs),
	SH_REG_GROUP_ENTRY(sh_regs_sh2),
	SH_REG_GROUP_ENTRY(sh_regs_sh2_sr),
};

static const struct sh_reg_group_info sh_reg_group_sh2a[] = {
	SH_REG_GROUP_ENTRY(sh_regs_gs),
	SH_REG_GROUP_ENTRY(sh_regs_sh2a),
	SH_REG_GROUP_ENTRY(sh_regs_fs),
	SH_REG_GROUP_ENTRY(sh_regs_fg),
	SH_REG_GROUP_ENTRY(sh_regs_banked_sh2a),
	SH_REG_GROUP_ENTRY(sh_regs_bc_sh2a),
};

static const struct sh_reg_group_info sh_reg_group_sh4[] = {
	SH_REG_GROUP_ENTRY(sh_regs_gs_sh3),
	SH_REG_GROUP_ENTRY(sh_regs_sh2),
	SH_REG_GROUP_ENTRY(sh_regs_sh3_sr),
	SH_REG_GROUP_ENTRY(sh_regs_fs),
	SH_REG_GROUP_ENTRY(sh_regs_fg),
	SH_REG_GROUP_ENTRY(sh_regs_sh3),
	SH_REG_GROUP_ENTRY(sh_regs_banked_sh3),
	/* TODO: SH3 / SH4 / ... */
};

static const struct sh_reg_model_info sh_reg_models[] = {
	[SH_REG_MODEL_SH]       = SH_REG_MODEL_ENTRY(sh_reg_group_sh),
	[SH_REG_MODEL_SH2A]     = SH_REG_MODEL_ENTRY(sh_reg_group_sh2a),
	[SH_REG_MODEL_SH4]      = SH_REG_MODEL_ENTRY(sh_reg_group_sh4),
	[SH_REG_MODEL_INVALID]  = {},
};

static int sh_reg_get_count(struct target *target, uint32_t *count)
{
	struct sh_info *sh = target_to_sh(target);
	const enum sh_reg_model model = sh->opt.reg_model;
	int c = 0;

	if (model >= SH_REG_MODEL_INVALID)
		return ERROR_FAIL;

	const struct sh_reg_model_info *m = &sh_reg_models[model];

	for (size_t i = 0; i < m->groups_len; i++){
		const struct sh_reg_group_info *g = &m->groups[i];
		for (size_t j = 0; j < g->regs_len; j++){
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

	for (size_t i = 0; i < m->groups_len; i++){
		const struct sh_reg_group_info *g = &m->groups[i];
		for (size_t j = 0; j < g->regs_len; j++){
			const struct sh_reg_info *r = &g->regs[j];
			if (r->index_gdb == index)
				return r;
		}
	}

	return NULL;
}

static int sh_reg_type_to_size(struct target *target, enum reg_type type)
{
	switch (type) {
		case REG_TYPE_INT16:
		case REG_TYPE_UINT16:
			return 16;

		case REG_TYPE_INT32:
		case REG_TYPE_UINT32:
		case REG_TYPE_IEEE_SINGLE:
			return 32;

		case REG_TYPE_INT64:
		case REG_TYPE_UINT64:
		case REG_TYPE_IEEE_DOUBLE:
			return 64;

		default:
			return 0;
	}
}

static int sh_reg_get_direct(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;

	LOG_TARGET_DEBUG(target, "direct reg read, %" PRIu32, ri->acc.direct);

	uint32_t value;	/* All direct registers are 32-bit */
	ret = sh_mon_read_core_reg(target, ri->acc.direct, &value);
	if (ret != ERROR_OK)
		return ret;

	buf_set_u32(reg->value, 0, 32, value);
	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_set_direct(struct reg *reg, uint8_t *buf)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;

	LOG_TARGET_DEBUG(target, "direct reg write, %" PRIu32, ri->acc.direct);

	/* All direct registers are 32-bits */
	const uint32_t value = buf_get_u32(buf, 0, 32);

	ret = sh_mon_write_core_reg(target, ri->acc.direct, value);
	if (ret != ERROR_OK)
		return ret;

	memcpy(reg->value, buf, reg->size / 8);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_get_indirect(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	const struct sh_reg_acc_indirect_info *acc = ri->acc.indirect;

	LOG_TARGET_DEBUG(target, "indirect reg read, %" PRIu32, ri->index_gdb);

	uint32_t value[2] = {0};
	if (!acc)
		return ERROR_FAIL;

	if (acc->rd_len == 1){
		ret = sh_mon_exec_insn(target, acc->rd_seq[0], 0, &value[0]);
		if (ret != ERROR_OK)
			return ret;
	} else {
		/* TODO: Handle multi-instruction reads
		 *
		 * 64-bit registers cannot be accessed using a single instruction,
		 * do twice with MSB first
		 */

		if (reg->size == 32) {
			ret = sh_mon_exec_seq(target, acc->rd_seq, acc->rd_len, 0, &value[0]);
			if (ret != ERROR_OK)
				return ret;
		}
	}

	uint64_t value64 = ((uint64_t)value[0] << 32) | value[1];
	switch (reg->size) {
		case 32:
			buf_set_u32(reg->value, 0, 32, value[0]);
			break;
		case 64:
			buf_set_u64(reg->value, 0, 64, value64);
			break;
	}

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_set_indirect(struct reg *reg, uint8_t *buf)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	const struct sh_reg_acc_indirect_info *acc = ri->acc.indirect;

	uint64_t value64;
	uint32_t value[2];
	switch (reg->size) {
		case 32:
			value[0] = buf_get_u32(buf, 0, 32);
			break;

		case 64:
			value64 = buf_get_u64(buf, 0, 64);
			value[0] = value64 >> 32;
			value[1] = value64 & 0xFFFFFFFFU;
			break;

		default:
			return ERROR_FAIL;
	}

	if (!acc)
		return ERROR_FAIL;

	if (acc->wr_len == 1){
		ret = sh_mon_exec_insn(target, acc->wr_seq[0], value[0], NULL);
		if (ret != ERROR_OK)
			return ret;
	} else {
		/* TODO: Handle multi-instruction writes
		 *
		 * 64-bit registers cannot be accessed using a single instruction,
		 * do twice with MSB first
		 */

		if (reg->size == 32) {
			ret = sh_mon_exec_seq(target, acc->wr_seq, acc->wr_len, value[0], NULL);
			if (ret != ERROR_OK)
				return ret;
		}
	}

	/* So we don't need to switch case again */
	memcpy(reg->value, buf, reg->size / 8);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_determine_banked(struct sh_info *sh, const struct sh_reg_info *ri, bool *indirect)
{
	int ret;

	/* MD marks the r0-r7 which is used by the current program. */
	if (ri->acc.banked & SH_REG_SR_MD_MASK) {
		/* Read SR cache */
		struct reg *r_sr = register_get_by_name(sh->reg_cache, "sr", false);
		if (!r_sr)
			return ERROR_FAIL;
		if (!r_sr->valid) {
			ret = r_sr->type->get(r_sr);
			if (ret != ERROR_OK)
				return ret;
		}

		uint32_t sr_context = buf_get_u32(r_sr->value, 0, 32);

		/* The original program runs at privileged mode, RB needs to be checked */
		if (sr_context & SH_REG_SR_MD_MASK) {
			/* The SR in the context does not match what was latched when break entered,
			 * means GDB has written to SR to change the active bank.
			 */

			if ((sr_context & SH_REG_SR_RB_MASK) != (sh->sr_break & SH_REG_SR_RB_MASK))
				*indirect = true;
		} else {
			/* In user mode, only bank 0 is used by program, but in rare cases,
			 * the exception handler set SSR.RB=1 before leaving exception routine,
			 * which may cause the program running on bank 0 with SR.RB == 1.
			 * As the monitor runs in privileged mode (MD == 1), the bank 1 is incorrectly
			 * loaded into the context instead of the actual running bank 0.
			 */

			if (sh->sr_break & SH_REG_SR_RB_MASK)
				*indirect = true;
		}
	} else {
		/* RB marks absolute bank register bank */
		if ((sh->sr_break & SH_REG_SR_RB_MASK) ^ (ri->acc.banked & SH_REG_SR_RB_MASK))
			*indirect = true;
	}

	return 0;
}

static int sh_reg_get_banked(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "3/4 banked reg read, %" PRIu32, ri->index_gdb);

	bool indirect = false;

	ret = sh_reg_determine_banked(sh, ri, &indirect);
	if (ret != ERROR_OK)
		return ret;

	uint32_t value;	/* All banked registers are 32-bit */

	int reg_id = ri->acc.banked & ~(SH_REG_SR_MD_MASK | SH_REG_SR_RB_MASK);
	if (indirect) {
		/* Craft indirect instruction sequence */
		const uint16_t inst[] = {0x4583 | (reg_id << 4U)};

		ret = sh_mon_exec_seq(target, inst, ARRAY_SIZE(inst), 0, &value);
	} else
		ret = sh_mon_read_core_reg(target, reg_id, &value);

	if (ret != ERROR_OK)
		return ret;

	buf_set_u32(reg->value, 0, 32, value);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static void sh_reg_invalidate_banked(struct target *target, const struct reg *self, int reg_id)
{
	struct sh_info *sh = target_to_sh(target);
	struct reg_cache *cache = sh->reg_cache;

	for (unsigned int n = 0; n < cache->num_regs; n++) {
		struct reg *reg = &cache->reg_list[n];
		struct sh_reg *r = reg->arch_info;

		if (!reg->exist || reg == self)
			continue;

		if (r->reg->acc_type != SH_REG_ACC_TYPE_BANKED)
			continue;

		const int acc = r->reg->acc.banked;
		if (reg_id >= 0) {
			if ((int)(acc & ~(SH_REG_SR_MD_MASK | SH_REG_SR_RB_MASK)) != reg_id)
				continue;
		} else if (!(acc & SH_REG_SR_MD_MASK))
			continue;

		reg->valid = false;
		reg->dirty = false;
	}
}

static int sh_reg_set_banked(struct reg *reg, uint8_t *buf)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "3/4 banked reg write, %" PRIu32, ri->index_gdb);

	/* Check which bank is in use when the monitor break saves the context. */
	bool indirect = false;

	ret = sh_reg_determine_banked(sh, ri, &indirect);
	if (ret != ERROR_OK)
		return ret;

	const uint32_t value = buf_get_u32(buf, 0, 32);	/* All banked registers are 32-bit */

	int reg_id = ri->acc.banked & ~(SH_REG_SR_MD_MASK | SH_REG_SR_RB_MASK);
	if (indirect) {
		/* Craft indirect instruction sequence */
		const uint16_t inst[] = {0x4487 | (reg_id << 4U)};

		ret = sh_mon_exec_seq(target, inst, ARRAY_SIZE(inst), value, NULL);
	} else
		ret = sh_mon_write_core_reg(target, reg_id, value);

	if (ret != ERROR_OK)
		return ret;

	sh_reg_invalidate_banked(target, reg, reg_id);

	memcpy(reg->value, buf, reg->size / 8);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_get_banked_2a(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "2a banked reg read, %" PRIu32, ri->index_gdb);

	/* TODO: SH-3/SH-4 does not have BN register and requires SR bit RB to be examined. */
	struct reg *r_bn = register_get_by_name(sh->reg_cache, "bn", false);
	if (!r_bn)
		return ERROR_FAIL;

	if (reg != r_bn) {
		/* Craft LDBANK instruction
		 * mov.l @r4, r1 - ldbank @r1, r0 - mov.l r0, @r4
		 */

		const uint16_t inst[] = {0x6142, 0x41E5, 0x2402};
		const uint32_t bn = buf_get_u32(r_bn->value, 0, 32);
		const uint32_t ent = (bn << 7U) | (ri->acc.banked << 2U);

		uint32_t value;	/* All banked registers are 32-bit */
		ret = sh_mon_exec_seq(target, inst, ARRAY_SIZE(inst), ent, &value);
		if (ret != ERROR_OK)
			return ret;

		buf_set_u32(reg->value, 0, 32, value);
	}

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static void sh_reg_invalidate_banked_2a(struct target *target)
{
	struct sh_info *sh = target_to_sh(target);
	struct reg_cache *cache = sh->reg_cache;

	/* Copied from register_cache_invalidate() but with additional check */
	for (unsigned int n = 0; n < cache->num_regs; n++) {
		struct reg *reg = &cache->reg_list[n];
		struct sh_reg *r = reg->arch_info;

		if (!reg->exist)
			continue;

		if (r->reg->acc_type != SH_REG_ACC_TYPE_BANKED_2A)
			continue;

		reg->valid = false;
		reg->dirty = false;
	}
}

static int sh_reg_set_banked_2a(struct reg *reg, uint8_t *buf)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "banked reg write, %" PRIu32, ri->index_gdb);

	/* TODO: SH-3/SH-4 does not have BN register and requires SR bit RB to be examined. */
	struct reg *r_bn = register_get_by_name(sh->reg_cache, "bn", false);
	if (!r_bn)
		return ERROR_FAIL;

	/* All banked registers are 32bit */
	const uint32_t value = buf_get_u32(buf, 0, 32);

	if (reg != r_bn) {
		/* STBANK requires writting both control word and data payload,
		 * therefore it does not fit in the 32bit data register.
		 * Here we do things into two parts at a cost of being not atomic:
		 *
		 * 1: Pack the upper 16bit of the register into high 16bit of the control word,
		 * then do a STBANK to higher part of the register.
		 * 2: Do the same to lower 16bit of the register.
		 */

		/* First part: register H */
		const uint16_t inst_h[] = {0x6142, 0x621D, 0x42E5, 0x210D, 0x6019, 0x42E1};
		const uint16_t inst_l[] = {0x6142, 0x621D, 0x42E5, 0x6009, 0x210D, 0x6013, 0x42E1};
		const uint32_t bn = buf_get_u32(r_bn->value, 0, 32);
		const uint32_t ent_h = (bn << 7U) | (ri->acc.banked << 2U) | (value & 0xFFFF0000U);
		const uint32_t ent_l = (bn << 7U) | (ri->acc.banked << 2U) | (value << 16U);

		ret = sh_mon_exec_seq(target, inst_h, ARRAY_SIZE(inst_h), ent_h, NULL);
		if (ret != ERROR_OK)
			return ret;

		ret = sh_mon_exec_seq(target, inst_l, ARRAY_SIZE(inst_l), ent_l, NULL);
		if (ret != ERROR_OK)
			return ret;
	} else {
		/* Trick here:
		 * Register BN(63) is an un-named register which is operated
		 * by GDB to perform banked register operations.
		 *
		 * Invalidate all banked registers if BN has changed
		 *
		 * TODO: reset only banked register cache.
		 */

		if (value >= sh->opt.reg_banks)
			return ERROR_FAIL;

		sh_reg_invalidate_banked_2a(target);
	}


	memcpy(reg->value, buf, reg->size / 8);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_get_mapped(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	const struct sh_reg_acc_mapped_info *mi = &ri->acc.mapped;

	LOG_TARGET_DEBUG(target, "memory mapped reg read, %" PRIu32, ri->index_gdb);

	uint8_t buf[4];
	uint32_t value;

	ret = sh_mem_read(target, mi->addr, mi->size, 1, buf);
	if (ret != ERROR_OK)
		return ret;

	switch (mi->size) {
		case 2:
			value = target_buffer_get_u16(target, buf);
			break;

		default:
		case 4:
			value = target_buffer_get_u32(target, buf);
			break;
	}

	buf_set_u32(reg->value, 0, reg->size, value);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_set_mapped(struct reg *reg, uint8_t *buf)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;
	const struct sh_reg_acc_mapped_info *mi = &ri->acc.mapped;

	LOG_TARGET_DEBUG(target, "memory mapped reg write, %" PRIu32, ri->index_gdb);

	uint8_t buf_target[4] = {0};
	uint32_t value = buf_get_u32(buf, 0, reg->size);

	switch (mi->size) {
		case 2:
			target_buffer_set_u16(target, buf_target, value);
			break;

		default:
		case 4:
			target_buffer_set_u32(target, buf_target, value);
			break;
	}

	ret = sh_mem_write(target, mi->addr, mi->size, 1, buf_target);
	if (ret != ERROR_OK)
		return ret;

	memcpy(reg->value, buf, reg->size / 8);

	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_sh3_sr_acc_get(struct reg *reg)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	struct target *target = r->target;

	LOG_TARGET_DEBUG(target, "sh3 sr read");

	uint32_t value;
	ret = sh_mon_read_core_reg(target, SH_MON_REG_IDX_SR, &value);
	if (ret != ERROR_OK)
		return ret;

	buf_set_u32(reg->value, 0, 32, value);
	reg->valid = true;
	reg->dirty = false;

	return 0;
}

static int sh_reg_sh3_sr_acc_set(struct reg *reg, uint8_t *buf)
{
	int ret;
	struct sh_reg *r = reg->arch_info;
	struct target *target = r->target;

	LOG_TARGET_DEBUG(target, "sh3 sr write");

	/* All direct registers are 32-bits */
	const uint32_t value = buf_get_u32(buf, 0, 32);

	ret = sh_mon_write_core_reg(target, SH_MON_REG_IDX_SR, value);
	if (ret != ERROR_OK)
		return ret;

	memcpy(reg->value, buf, reg->size / 8);

	reg->valid = true;
	reg->dirty = false;

	sh_reg_invalidate_banked(target, NULL, -1);

	return 0;
}

int sh_reg_get(struct reg *reg)
{
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	switch (ri->acc_type){
		case SH_REG_ACC_TYPE_DIRECT:
			return sh_reg_get_direct(reg);

		case SH_REG_ACC_TYPE_INDIRECT:
			return sh_reg_get_indirect(reg);

		case SH_REG_ACC_TYPE_BANKED:
			return sh_reg_get_banked(reg);

		case SH_REG_ACC_TYPE_BANKED_2A:
			return sh_reg_get_banked_2a(reg);

		case SH_REG_ACC_TYPE_MAPPED:
			return sh_reg_get_mapped(reg);

		case SH_REG_ACC_TYPE_SPECIAL:
			return ri->acc.special->get(reg);

		default:
			return ERROR_FAIL;
	}
}

int sh_reg_set(struct reg *reg, uint8_t *buf)
{
	struct sh_reg *r = reg->arch_info;
	const struct sh_reg_info *ri = r->reg;
	struct target *target = r->target;

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	switch (ri->acc_type){
		case SH_REG_ACC_TYPE_DIRECT:
			return sh_reg_set_direct(reg, buf);

		case SH_REG_ACC_TYPE_INDIRECT:
			return sh_reg_set_indirect(reg, buf);

		case SH_REG_ACC_TYPE_BANKED:
			return sh_reg_set_banked(reg, buf);

		case SH_REG_ACC_TYPE_BANKED_2A:
			return sh_reg_set_banked_2a(reg, buf);

		case SH_REG_ACC_TYPE_MAPPED:
			return sh_reg_set_mapped(reg, buf);

		case SH_REG_ACC_TYPE_SPECIAL:
			return ri->acc.special->set(reg, buf);

		default:
			return ERROR_FAIL;
	}
}

static struct reg_arch_type sh_reg_type = {
	.get = sh_reg_get,
	.set = sh_reg_set,
};

static int sh_reg_build_arch_list(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	ret = sh_reg_get_count(target, &sh->arch_reg_len);
	if (ret != ERROR_OK)
		return ret;

	sh->arch_reg = calloc(sh->arch_reg_len, sizeof(struct sh_reg));
	if (!sh->arch_reg)
		return ERROR_FAIL;

	/* Populate arch_reg list with const structures, ordered by GDB index */
	for (uint32_t i = 0; i < sh->arch_reg_len; i++) {
		const struct sh_reg_info *ri = sh_reg_get_info(target, i);
		struct sh_reg *r = &sh->arch_reg[i];

		r->target = target;
		if (ri){
			r->data_type.type = ri->type;
			r->reg = ri;
		}
	}

	return 0;
}

int sh_reg_setup_cache(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "building reg cache");

	struct reg_cache **p_cache =
		register_get_last_cache_p(&target->reg_cache);

	ret = sh_reg_build_arch_list(target);
	if (ret != ERROR_OK)
		return ret;

	struct reg_cache *cache = calloc(1, sizeof(*cache));
	if (!cache)
		return ERROR_FAIL;

	cache->name = "sh registers";
	cache->num_regs = sh->arch_reg_len;

	cache->reg_list = calloc(sh->arch_reg_len, sizeof(struct reg));
	if (!cache->reg_list){
		free(cache);

		return ERROR_FAIL;
	}

	for (unsigned int i = 0; i < cache->num_regs; i++){
		struct sh_reg *ar = &sh->arch_reg[i];
		const struct sh_reg_info *ri = ar->reg;
		struct reg *r = &cache->reg_list[i];

		if (ri == NULL)
			r->exist = false;
		else {
			r->name = ri->name;
			r->number = ri->index_gdb;
			r->size = sh_reg_type_to_size(target, ri->type);
			r->reg_data_type = &ar->data_type;
			r->value = ar->value;
			r->exist = true;
			r->type = &sh_reg_type;
			r->arch_info = ar;
			r->dirty = false;
			r->valid = false;
		}
	}

	sh->reg_cache = cache;
	*p_cache = cache;

	LOG_TARGET_DEBUG(target,
		"reg cache cpu=%" PRIu32 ", count=%" PRIu32,
		sh->opt.reg_model,
		sh->arch_reg_len);

	return 0;
}

int sh_reg_build_gdb_list_all(struct target *target, struct reg ***reg_list, int *reg_list_size)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	uint32_t arch_size;
	ret = sh_reg_get_count(target, &arch_size);
	if (ret != ERROR_OK)
		return ret;

	*reg_list_size = arch_size;

	*reg_list = malloc(arch_size * sizeof(struct reg *));
	if (!*reg_list)
		return ERROR_FAIL;

	for (uint32_t i = 0; i < arch_size; i++)
		(*reg_list)[i] = &sh->reg_cache->reg_list[i];

	return 0;
}

int sh_reg_build_gdb_list_general(struct target *target, struct reg ***reg_list, int *reg_list_size)
{
	struct sh_info *sh = target_to_sh(target);

	*reg_list = NULL;

	int count = 0;
	for (uint32_t i = 0; i < sh->arch_reg_len; i++) {
		const struct sh_reg_info *ri = sh->arch_reg[i].reg;
		if (ri == NULL)
			continue;

		if (ri->class != REG_CLASS_GENERAL)
			continue;

		count++;

		struct reg **nrl = realloc(*reg_list, count * sizeof(struct reg *));
		if (!nrl) {
			if (*reg_list)
				free(*reg_list);

			return ERROR_FAIL;
		}

		*reg_list = nrl;
		(*reg_list)[count - 1] = &sh->reg_cache->reg_list[i];
	}

	*reg_list_size = count;

	return 0;
}

static int sh_reg_set_named(struct target *target, const char *name, uint32_t value)
{
	struct sh_info *sh = target_to_sh(target);
	struct reg *reg_named = register_get_by_name(sh->reg_cache, name, false);

	if (!reg_named)
		return ERROR_FAIL;

	uint8_t buf[4];
	buf_set_u32(buf, 0, 32, value);

	return sh_reg_set(reg_named, buf);
}

static int sh_reg_get_named(struct target *target, const char *name, uint32_t *value)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	struct reg *reg_named = register_get_by_name(sh->reg_cache, name, false);

	if (!reg_named)
		return ERROR_FAIL;

	ret = sh_reg_get(reg_named);
	if (ret != ERROR_OK)
		return ret;

	*value = buf_get_u32(reg_named->value, 0, 32);

	return 0;
}

int sh_reg_set_pc(struct target *target, uint32_t pc)
{
	return sh_reg_set_named(target, "pc", pc);
}

int sh_reg_get_pc(struct target *target, uint32_t *pc)
{
	return sh_reg_get_named(target, "pc", pc);
}

int sh_reg_set_sp(struct target *target, uint32_t sp)
{
	return sh_reg_set_named(target, "r15", sp);
}

int sh_reg_get_sp(struct target *target, uint32_t *sp)
{
	return sh_reg_get_named(target, "r15", sp);
}

int sh_reg_get_sr(struct target *target, uint32_t *sr)
{
	return sh_reg_get_named(target, "sr", sr);
}
