/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/bits.h>
#include <helper/log.h>
#include <target/breakpoints.h>

#include "sh.h"
#include "sh_mem.h"
#include "sh_mon.h"
#include "sh_hbc.h"
#include "sh_hbc_def.h"

#define SH_HBC_4_MAX_BREAKPOINTS 2	/* HBC channel 1-2 (T, U) */
#define SH_HBC_4_MAX_WATCHPOINTS 1	/* HBC channel 3   (V)    */

#define SH_HBC_4_MAX_CHANNELS (SH_HBC_4_MAX_BREAKPOINTS + SH_HBC_4_MAX_WATCHPOINTS + 1)

#define SH_HBC_4_CHANNEL_STEP      0	/* HBC Channel 0 (S) */
#define SH_HBC_4_CHANNEL_BRK_START 1
#define SH_HBC_4_CHANNEL_BRK_END   2

#define SH_HBC_4_REG_OFFS_BDR3  (0x200000U + 0xB0U)	/* Only present on channel 3 (V) */
#define SH_HBC_4_REG_OFFS_BDMR3 (0x200000U + 0xB4U)	/* Only present on channel 3 (V) */
#define SH_HBC_4_REG_OFFS_BRCRS (0x200000U + 0xB8U)	/* BRCR for channel 0-3 (S, T, U, V) */
#define SH_HBC_4_REG_OFFS_BRCRA (0x200000U + 0xC0U)	/* BRCR for channel 4-5 (A, B) */

#define SH_HBC_4_REG_OFFS_BAR(x)  (0x200080U + (x) * 0x0CU)	/* Channel N break address */
#define SH_HBC_4_REG_OFFS_BAMR(x) (0x200084U + (x) * 0x0CU)	/* Channel N break address mask */
#define SH_HBC_4_REG_OFFS_BBR(x)  (0x200088U + (x) * 0x0CU)	/* Channel N break bus cycle */
#define SH_HBC_4_REG_OFFS_BASR(x) (0x000090U + (x) * 0x04U)	/* Channel N break ASID */

#define SH_HBC_4_REG_BRCRS_MASK_CMF(x) (0x8000U >> x)
#define SH_HBC_4_REG_BRCRS_MASK_PCB(x) (0x0800U >> (2 * x))	/* PC break control */
#define SH_HBC_4_REG_BRCRS_MASK_BIE(x) (0x0400U >> (2 * x))	/* Break request enable */

#define SH_HBC_4_BAR_INVALID UINT32_MAX
#define SH_HBC_4_BAMR_ANY    (7U)

#define SH_HBC_REG(b, x) ((uint32_t )(b + SH_HBC_4_REG_OFFS_ ## x))

/*
 * Channel assignment:
 * Channel   0 is used for step
 * Channel 1-2 are used for general hardware breakpoints
 * Channel   3 is used for data watchpoints
 *
 */

union sh_hbc_model_option {
	uint32_t v;
};

struct sh_hbc_model_state {
	union sh_hbc_model_option option;
};

static int sh_hbc_ops_4_dump_regs(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	uint32_t addr;
	uint16_t val16;

	addr = SH_HBC_REG(sh->hbc.addr, BRCRS);
	ret = sh_mem_read16(target, addr, &val16);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_DEBUG(target, "brcrs=0x%08" PRIx16, val16);

	return 0;
}

static int sh_hbc_ops_4_step(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(SH_HBC_4_CHANNEL_STEP));
	const uint32_t bbr = SH_HBC_REG(sh->hbc.addr, BBR(SH_HBC_4_CHANNEL_STEP));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(SH_HBC_4_CHANNEL_STEP));
	const uint32_t brcrs = SH_HBC_REG(sh->hbc.addr, BRCRS);
	const uint32_t pcb = SH_HBC_4_REG_BRCRS_MASK_PCB(SH_HBC_4_CHANNEL_STEP);
	const uint32_t bie = SH_HBC_4_REG_BRCRS_MASK_BIE(SH_HBC_4_CHANNEL_STEP);

	/* Arm STEP channel */
	ret = sh_mem_write32(target, bar, 0);
	if (ret != ERROR_OK)
		return ret;

	/* TODO: Use bit macro */
	ret = sh_mem_write16(target, bbr, 0x0014);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write8(target, bamr, SH_HBC_4_BAMR_ANY);
	if (ret != ERROR_OK)
		return ret;

	return sh_mem_set16(target, brcrs, pcb | bie);
}

static int sh_hbc_ops_4_post_step(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(SH_HBC_4_CHANNEL_STEP));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(SH_HBC_4_CHANNEL_STEP));
	const uint32_t brcrs = SH_HBC_REG(sh->hbc.addr, BRCRS);
	const uint32_t pcb = SH_HBC_4_REG_BRCRS_MASK_PCB(SH_HBC_4_CHANNEL_STEP);
	const uint32_t bie = SH_HBC_4_REG_BRCRS_MASK_BIE(SH_HBC_4_CHANNEL_STEP);
	const uint32_t cmf = SH_HBC_4_REG_BRCRS_MASK_CMF(SH_HBC_4_CHANNEL_STEP);

	/* Disarm STEP channel and clear flags */
	ret = sh_mem_clear16(target, brcrs, cmf | bie | pcb);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bar, SH_HBC_4_BAR_INVALID);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write8(target, bamr, 0U);
	if (ret != ERROR_OK)
		return ret;

	return ERROR_OK;
}

static int sh_hbc_ops_4_add_bp(struct target *target, struct breakpoint *breakpoint)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint32_t brcrs = SH_HBC_REG(sh->hbc.addr, BRCRS);

	/* First, we need to find the first free channel in BP list. */
	uint16_t brcrs_value;

	ret = sh_mem_read16(target, brcrs, &brcrs_value);
	if (ret != ERROR_OK)
		return ret;

	uint8_t bpid = 0xFF;
	for (uint8_t i = SH_HBC_4_CHANNEL_BRK_START; i <= SH_HBC_4_CHANNEL_BRK_END; i++) {
		const uint32_t bie = SH_HBC_4_REG_BRCRS_MASK_BIE(i);

		if ((brcrs_value & bie) == 0) {
			bpid = i;

			break;
		}
	}

	if (bpid == 0xFF)
		return ERROR_TARGET_RESOURCE_NOT_AVAILABLE;

	/* We have a breakpoint. Configure it. */
	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(bpid));
	const uint32_t bbr = SH_HBC_REG(sh->hbc.addr, BBR(bpid));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(bpid));
	const uint32_t pcb = SH_HBC_4_REG_BRCRS_MASK_PCB(bpid);
	const uint32_t bie = SH_HBC_4_REG_BRCRS_MASK_BIE(bpid);
	const uint32_t cmf = SH_HBC_4_REG_BRCRS_MASK_CMF(bpid);

	ret = sh_mem_write32(target, bar, breakpoint->address);
	if (ret != ERROR_OK)
		return ret;

	/* TODO: Use bit macro */
	ret = sh_mem_write16(target, bbr, 0x0014);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write8(target, bamr, 0x04U);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_clear16(target, brcrs, pcb | cmf);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_set16(target, brcrs, bie);
	if (ret != ERROR_OK)
		return ret;

	breakpoint_hw_set(breakpoint, bpid);

	return 0;
}

static int sh_hbc_ops_4_remove_bp(struct target *target, struct breakpoint *breakpoint)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint8_t bpid = breakpoint->number;

	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(bpid));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(bpid));
	const uint32_t brcrs = SH_HBC_REG(sh->hbc.addr, BRCRS);
	const uint32_t pcb = SH_HBC_4_REG_BRCRS_MASK_PCB(bpid);
	const uint32_t bie = SH_HBC_4_REG_BRCRS_MASK_BIE(bpid);
	const uint32_t cmf = SH_HBC_4_REG_BRCRS_MASK_CMF(bpid);

	/* Disarm STEP channel and clear flags */
	ret = sh_mem_clear16(target, brcrs, cmf | bie | pcb);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bar, SH_HBC_4_BAR_INVALID);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write8(target, bamr, 0U);
	if (ret != ERROR_OK)
		return ret;

	breakpoint->is_set = false;

	return 0;
}

static int sh_hbc_ops_4_post_bp(struct target *target, struct breakpoint *breakpoint)
{
	struct sh_info *sh = target_to_sh(target);

	const uint8_t bpid = breakpoint->number;

	if (bpid < SH_HBC_4_CHANNEL_BRK_START || bpid > SH_HBC_4_CHANNEL_BRK_END)
		return ERROR_BREAKPOINT_NOT_FOUND;

	const uint32_t brcrs = SH_HBC_REG(sh->hbc.addr, BRCRS);
	const uint32_t cmf = SH_HBC_4_REG_BRCRS_MASK_CMF(bpid);

	return sh_mem_clear16(target, brcrs, cmf);
}

static int sh_hbc_ops_4_init(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	if (!sh->hbc.state) {
		struct sh_hbc_model_state *st = malloc(sizeof(struct sh_hbc_model_state));
		if (!st)
			return ERROR_FAIL;

		memset(st, 0, sizeof(struct sh_hbc_model_state));

		sh->hbc.state = st;
		st->option.v = sh->opt.hbc_arg;
	}

	ret = sh_hbc_ops_4_dump_regs(target);
	if (ret != ERROR_OK)
		return ret;

	/* Disable all break channels */
	ret = sh_mem_write16(target, SH_HBC_REG(sh->hbc.addr, BRCRS), 0U);
	if (ret != ERROR_OK)
		return ret;

	for (uint8_t ch = 0; ch < SH_HBC_4_MAX_CHANNELS; ch++) {
		const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(ch));
		const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(ch));

		ret = sh_mem_write8(target, bamr, 0U);
		if (ret != ERROR_OK)
			return ret;

		ret = sh_mem_write32(target, bar, SH_HBC_4_BAR_INVALID);
		if (ret != ERROR_OK)
			return ret;
	}

	return 0;
}

const struct sh_hbc_model_ops sh_hbc_ops_4 = {
	.init = sh_hbc_ops_4_init,
	.step = sh_hbc_ops_4_step,
	.post_step = sh_hbc_ops_4_post_step,
	.add_breakpoint = sh_hbc_ops_4_add_bp,
	.remove_breakpoint = sh_hbc_ops_4_remove_bp,
	.post_breakpoint = sh_hbc_ops_4_post_bp,
};
