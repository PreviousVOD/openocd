/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/bits.h>
#include <helper/log.h>
#include <target/breakpoints.h>

#include "sh.h"
#include "sh_mon.h"
#include "sh_hbc.h"
#include "sh_hbc_def.h"

#define SH_HBC_2A_MAX_BREAKPOINTS       7	/* HBC channel 3-9 */
#define SH_HBC_2A_MAX_WATCHPOINTS       2	/* HBC channel 0/1 */

#define SH_HBC_2A_MAX_CHANNELS (SH_HBC_2A_MAX_BREAKPOINTS + SH_HBC_2A_MAX_WATCHPOINTS + 1)

#define SH_HBC_2A_CHANNEL_STEP          2

#define SH_HBC_2A_BASE                  0xFFFC0800U
#define SH_HBC_2A_REG_OFFS_BRCR         0xC0U
#define SH_HBC_2A_REG_OFFS_BRENR        0xCCU	/* Break channel enable */
#define SH_HBC_2A_REG_OFFS_CCMFR        0xF0U	/* Break channel match flag */

#define SH_HBC_2A_REG_OFFS_BAR(x)       (x * 0x10 + 0x00U)	/* Channel N (0..9) break address */
#define SH_HBC_2A_REG_OFFS_BAMR(x)      (x * 0x10 + 0x04U)	/* Channel N (0..9) break address
								 * mask */
#define SH_HBC_2A_REG_OFFS_BDR(x)       (x * 0x10 + 0x08U)	/* Channel N (0..1) Break data */
#define SH_HBC_2A_REG_OFFS_BDMR(x)      (x * 0x10 + 0x0CU)	/* Channel N (0..1) break data mask
								*/
#define SH_HBC_2A_REG_OFFS_BBR(x)       (x * 0x10 + 0xA0U)	/* Channel N (0..1) break bus cycle
								*/

#define SH_HBC_2A_REG_BRCR_PCB      5U
#define SH_HBC_2A_REG_BRENR_CHN     0U

#define SH_HBC_REG(x) ((uint32_t )(SH_HBC_2A_BASE + SH_HBC_2A_REG_OFFS_ ## x))

/*
 * Channel assignment:
 * Channel 0/1 are used for data watchpoints
 * Channel   2 is used for step
 * Channel 3-9 are used for general hardware breakpoints
 *
 */

union sh_hbc_model_option {
	uint32_t v;
	struct {
		uint32_t nr_chnls : 4;
	};
};

struct sh_hbc_channel_state {
	bool enabled;
};

struct sh_hbc_model_state {
	union sh_hbc_model_option option;
	struct sh_hbc_channel_state channels[SH_HBC_2A_MAX_CHANNELS];
};

static int sh_hbc_ops_2a_dump_regs(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	struct sh_hbc_model_state *st = sh->hbc.state;

	LOG_TARGET_DEBUG(target, "nr_chnls=%" PRIu32, st->option.nr_chnls);

	uint32_t addr;
	uint32_t val;

	addr = SH_HBC_REG(BRCR);
	ret = sh_hbc_reg_read32(target, addr, &val);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_DEBUG(target, "brcr=0x%08" PRIx32, val);

	addr = SH_HBC_REG(BRENR);
	ret = sh_hbc_reg_read32(target, addr, &val);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_DEBUG(target, "brenr=0x%08" PRIx32, val);

	addr = SH_HBC_REG(CCMFR);
	ret = sh_hbc_reg_read32(target, addr, &val);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_DEBUG(target, "ccmfr=0x%08" PRIx32, val);

	return 0;
}

static int sh_hbc_ops_2a_init(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	struct sh_hbc_model_state *st = malloc(sizeof(struct sh_hbc_model_state));
	if (!st)
		return ERROR_FAIL;

	memset(st, 0, sizeof(struct sh_hbc_model_state));

	sh->hbc.state = st;
	st->option.v = sh->opt.hbc_arg;

	ret = sh_hbc_ops_2a_dump_regs(target);
	if (ret != ERROR_OK)
		return ret;

	/* Disable all break channels */
	ret = sh_hbc_reg_write32(target, SH_HBC_REG(BRENR), 0U);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_hbc_reg_write32(target, SH_HBC_REG(CCMFR), 0U);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

static int sh_hbc_ops_2a_step(struct target *target, bool on)
{
	int ret;

	const uint32_t bar = SH_HBC_REG(BAR(SH_HBC_2A_CHANNEL_STEP));
	const uint32_t bamr = SH_HBC_REG(BAMR(SH_HBC_2A_CHANNEL_STEP));
	const uint32_t brcr = SH_HBC_REG(BRCR);
	const uint32_t pcb = BIT(SH_HBC_2A_CHANNEL_STEP + SH_HBC_2A_REG_BRCR_PCB);
	const uint32_t brenr = SH_HBC_REG(BRENR);
	const uint32_t ccmfr = SH_HBC_REG(CCMFR);

	if (on) {
		/* Arm STEP channel */
		ret = sh_hbc_reg_write32(target, bar, 0);
		if (ret != ERROR_OK)
			return ret;

		ret = sh_hbc_reg_write32(target, bamr, 0xFFFFFFFFU);
		if (ret != ERROR_OK)
			return ret;

		ret = sh_hbc_reg_set32(target, brcr, pcb);
		if (ret != ERROR_OK)
			return ret;

		ret = sh_hbc_reg_set32(target, brenr, BIT(SH_HBC_2A_CHANNEL_STEP));

	} else {
		/* Disarm STEP channel and clear flags */
		ret = sh_hbc_reg_clear32(target, brenr, BIT(SH_HBC_2A_CHANNEL_STEP));
		if (ret != ERROR_OK)
			return ret;

		ret = sh_hbc_reg_clear32(target, brcr, pcb);
		if (ret != ERROR_OK)
			return ret;

		ret = sh_hbc_reg_write32(target, ccmfr, 0U);
		if (ret != ERROR_OK)
			return ret;
	}
	return 0;
}

static int sh_hbc_ops_2a_add_bp(struct target *target, struct breakpoint *breakpoint)
{
	return 0;
}

const struct sh_hbc_model_ops sh_hbc_ops_2a = {
	.init = sh_hbc_ops_2a_init,
	.step = sh_hbc_ops_2a_step,
	.add_breakpoint = sh_hbc_ops_2a_add_bp,
};
