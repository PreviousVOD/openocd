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

#define SH_HBC_2A_MAX_BREAKPOINTS       7	/* HBC channel 3-9 */
#define SH_HBC_2A_MAX_WATCHPOINTS       2	/* HBC channel 0/1 */

#define SH_HBC_2A_MAX_CHANNELS (SH_HBC_2A_MAX_BREAKPOINTS + SH_HBC_2A_MAX_WATCHPOINTS + 1)

#define SH_HBC_2A_CHANNEL_STEP          2
#define SH_HBC_2A_CHANNEL_BRK_START     3
#define SH_HBC_2A_CHANNEL_BRK_END       9

#define SH_HBC_2A_REG_OFFS_BRCR         0xC0U
#define SH_HBC_2A_REG_OFFS_BRENR        0xCCU	/* Break channel enable */
#define SH_HBC_2A_REG_OFFS_CCMFR        0xF0U	/* Break channel match flag */

#define SH_HBC_2A_REG_OFFS_BAR(x)  (x * 0x10 + 0x00U)	/* Channel N (0..9) break address */
#define SH_HBC_2A_REG_OFFS_BAMR(x) (x * 0x10 + 0x04U)	/* Channel N (0..9) break address mask */
#define SH_HBC_2A_REG_OFFS_BDR(x)  (x * 0x10 + 0x08U)	/* Channel N (0..1) Break data */
#define SH_HBC_2A_REG_OFFS_BDMR(x) (x * 0x10 + 0x0CU)	/* Channel N (0..1) break data mask */
#define SH_HBC_2A_REG_OFFS_BBR(x)  (x * 0x10 + 0xA0U)	/* Channel N (0..1) break bus cycle */

#define SH_HBC_2A_REG_BRCR_PCB      5U
#define SH_HBC_2A_REG_BRENR_CHN     0U

#define SH_HBC_2A_BAR_INVALID UINT32_MAX
#define SH_HBC_2A_BAMR_ANY    UINT32_MAX

#define SH_HBC_REG(b, x) ((uint32_t )(b + SH_HBC_2A_REG_OFFS_ ## x))

/*
 * Channel assignment:
 * Channel 0/1 are used for data watchpoints
 * Channel   2 is used for step
 * Channel 3-9 are used for general hardware breakpoints
 *
 */

union sh_hbc_model_option {
	uint32_t v;
};

struct sh_hbc_model_state {
	union sh_hbc_model_option option;
};

static int sh_hbc_ops_2a_dump_regs(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	uint32_t addr;
	uint32_t val;

	addr = SH_HBC_REG(sh->hbc.addr, BRCR);
	ret = sh_mem_read32(target, addr, &val);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_DEBUG(target, "brcr=0x%08" PRIx32, val);

	addr = SH_HBC_REG(sh->hbc.addr, BRENR);
	ret = sh_mem_read32(target, addr, &val);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_DEBUG(target, "brenr=0x%08" PRIx32, val);

	addr = SH_HBC_REG(sh->hbc.addr, CCMFR);
	ret = sh_mem_read32(target, addr, &val);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_DEBUG(target, "ccmfr=0x%08" PRIx32, val);

	return 0;
}

static int sh_hbc_ops_2a_init(struct target *target)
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

	ret = sh_hbc_ops_2a_dump_regs(target);
	if (ret != ERROR_OK)
		return ret;

	/* Disable all break channels */
	ret = sh_mem_write32(target, SH_HBC_REG(sh->hbc.addr, BRENR), 0U);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, SH_HBC_REG(sh->hbc.addr, CCMFR), 0U);
	if (ret != ERROR_OK)
		return ret;

	for (uint8_t ch = 0; ch < SH_HBC_2A_MAX_CHANNELS; ch++) {
		const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(ch));
		const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(ch));

		ret = sh_mem_write32(target, bamr, 0U);
		if (ret != ERROR_OK)
			return ret;

		ret = sh_mem_write32(target, bar, SH_HBC_2A_BAR_INVALID);
		if (ret != ERROR_OK)
			return ret;
	}

	return 0;
}

static int sh_hbc_ops_2a_step(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(SH_HBC_2A_CHANNEL_STEP));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(SH_HBC_2A_CHANNEL_STEP));
	const uint32_t brcr = SH_HBC_REG(sh->hbc.addr, BRCR);
	const uint32_t pcb = BIT(SH_HBC_2A_CHANNEL_STEP + SH_HBC_2A_REG_BRCR_PCB);
	const uint32_t brenr = SH_HBC_REG(sh->hbc.addr, BRENR);

	/* Arm STEP channel */
	ret = sh_mem_write32(target, bar, 0);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bamr, SH_HBC_2A_BAMR_ANY);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_set32(target, brcr, pcb);
	if (ret != ERROR_OK)
		return ret;

	return sh_mem_set32(target, brenr, BIT(SH_HBC_2A_CHANNEL_STEP));
}

static int sh_hbc_ops_2a_post_step(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(SH_HBC_2A_CHANNEL_STEP));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(SH_HBC_2A_CHANNEL_STEP));
	const uint32_t brcr = SH_HBC_REG(sh->hbc.addr, BRCR);
	const uint32_t pcb = BIT(SH_HBC_2A_CHANNEL_STEP + SH_HBC_2A_REG_BRCR_PCB);
	const uint32_t brenr = SH_HBC_REG(sh->hbc.addr, BRENR);
	const uint32_t ccmfr = SH_HBC_REG(sh->hbc.addr, CCMFR);

	/* Disarm STEP channel and clear flags */
	ret = sh_mem_clear32(target, brenr, BIT(SH_HBC_2A_CHANNEL_STEP));
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_clear32(target, brcr, pcb);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, ccmfr, 0U);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bar, SH_HBC_2A_BAR_INVALID);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bamr, 0U);
	if (ret != ERROR_OK)
		return ret;


	return ERROR_OK;
}

static int sh_hbc_ops_2a_add_bp(struct target *target, struct breakpoint *breakpoint)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	/* First, we need to find the first free channel in BP list. */
	uint32_t value;

	ret = sh_mem_read32(target, SH_HBC_REG(sh->hbc.addr, BRENR), &value);
	if (ret != ERROR_OK)
		return ret;

	uint8_t bpid = 0xFF;
	for (uint8_t i = SH_HBC_2A_CHANNEL_BRK_START; i <= SH_HBC_2A_CHANNEL_BRK_END; i++) {
		if ((value & BIT(i)) == 0) {
			bpid = i;

			break;
		}
	}

	if (bpid == 0xFF)
		return ERROR_TARGET_RESOURCE_NOT_AVAILABLE;

	/* We have a breakpoint. Configure it. */
	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(bpid));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(bpid));

	ret = sh_mem_write32(target, bar, breakpoint->address);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bamr, 0U);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_set32(target, SH_HBC_REG(sh->hbc.addr, BRENR), BIT(bpid));
	if (ret != ERROR_OK)
		return ret;

	breakpoint_hw_set(breakpoint, bpid);

	return 0;
}

static int sh_hbc_ops_2a_remove_bp(struct target *target, struct breakpoint *breakpoint)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint8_t bpid = breakpoint->number;

	const uint32_t bar = SH_HBC_REG(sh->hbc.addr, BAR(bpid));
	const uint32_t bamr = SH_HBC_REG(sh->hbc.addr, BAMR(bpid));
	const uint32_t ccmfr = SH_HBC_REG(sh->hbc.addr, CCMFR);

	ret = sh_mem_clear32(target, SH_HBC_REG(sh->hbc.addr, BRENR), BIT(bpid));
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bar, SH_HBC_2A_BAR_INVALID);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mem_write32(target, bamr, 0U);
	if (ret != ERROR_OK)
		return ret;

	/*
	 * Handle the condition when a breakpoint is set on the delay slot.
	 * The breakpoint will be triggered at the branch destination, not the exact breakpoint.
	 * post_bp will never be executed on that, so clearing the CCMFR anyway here.
	 */

	ret = sh_mem_write32(target, ccmfr, 0U);
	if (ret != ERROR_OK)
		return ret;

	breakpoint->is_set = false;

	return 0;
}

static int sh_hbc_ops_2a_post_bp(struct target *target, struct breakpoint *breakpoint)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint8_t bpid = breakpoint->number;

	if (bpid < 3 || bpid >= SH_HBC_2A_MAX_CHANNELS)
		return ERROR_BREAKPOINT_NOT_FOUND;

	const uint8_t fpos = 17 - bpid;
	const uint32_t ccmfr = SH_HBC_REG(sh->hbc.addr, CCMFR);

	uint32_t flag;

	ret = sh_mem_read32(target, ccmfr, &flag);
	if (ret != ERROR_OK)
		return ret;

	if ((flag & BIT(fpos)) == 0)
		LOG_TARGET_WARNING(target, "not our breakpoint?");

	ret = sh_mem_write32(target, ccmfr, 0U);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

const struct sh_hbc_model_ops sh_hbc_ops_2a = {
	.init = sh_hbc_ops_2a_init,
	.step = sh_hbc_ops_2a_step,
	.post_step = sh_hbc_ops_2a_post_step,
	.add_breakpoint = sh_hbc_ops_2a_add_bp,
	.remove_breakpoint = sh_hbc_ops_2a_remove_bp,
	.post_breakpoint = sh_hbc_ops_2a_post_bp,
};
