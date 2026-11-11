/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/log.h>
#include <target/breakpoints.h>

#include "sh.h"
#include "sh_hbc.h"
#include "sh_hbc_def.h"
#include "sh_mem.h"

extern const struct sh_hbc_model_ops sh_hbc_ops_2a;

static const struct sh_hbc_model_ops *sh_hbc_models[] = {
	[SH_HBC_SH2A] = &sh_hbc_ops_2a,
	[SH_HBC_INVALID] = NULL,
};

int sh_hbc_reg_write32(struct target *target, uint32_t addr, uint32_t value)
{
	return sh_mem_write32(target, addr, value);
}

int sh_hbc_reg_read32(struct target *target, uint32_t addr, uint32_t *value)
{
	return sh_mem_read32(target, addr, value);
}

int sh_hbc_reg_set32(struct target *target, uint32_t addr, uint32_t mask)
{
	int ret;
	uint32_t value;

	ret = sh_mem_read32(target, addr, &value);
	if (ret != ERROR_OK)
		return ret;

	value |= mask;

	return sh_mem_write32(target, addr, value);
}

int sh_hbc_reg_clear32(struct target *target, uint32_t addr, uint32_t mask)
{
	int ret;
	uint32_t value;

	ret = sh_mem_read32(target, addr, &value);
	if (ret != ERROR_OK)
		return ret;

	value &= ~mask;

	return sh_mem_write32(target, addr, value);
}


int sh_hbc_configure(struct target *target, uint32_t type)
{
	struct sh_info *sh = target_to_sh(target);

	if (type >= SH_HBC_INVALID)
		return ERROR_FAIL;

	sh->hbc.ops = sh_hbc_models[type];

	return 0;
}

int sh_hbc_init(struct target *target)
{
	struct sh_info *sh = target_to_sh(target);
	struct sh_hbc *hbc = &sh->hbc;
	const struct sh_hbc_model_ops *ops = hbc->ops;

	if (!hbc)
		return ERROR_FAIL;

	if (!ops) {
		LOG_TARGET_WARNING(target, "no hbc available, do not use hard breakpoints.");
		return 0;
	}

	LOG_TARGET_DEBUG(target, "reset hbc");

	if (ops->init)
		return ops->init(target);

	return ERROR_OK;
}

int sh_hbc_step(struct target *target)
{
	struct sh_info *sh = target_to_sh(target);
	struct sh_hbc *hbc = &sh->hbc;
	const struct sh_hbc_model_ops *ops = hbc->ops;

	if (!hbc)
		return ERROR_FAIL;

	LOG_TARGET_DEBUG(target, "handle step");

	if (ops && ops->step)
		return ops->step(target);

	return ERROR_FAIL;
}

int sh_hbc_post_step(struct target *target)
{
	struct sh_info *sh = target_to_sh(target);
	struct sh_hbc *hbc = &sh->hbc;
	const struct sh_hbc_model_ops *ops = hbc->ops;

	if (!hbc)
		return ERROR_FAIL;

	LOG_TARGET_DEBUG(target, "handle post step");

	if (ops && ops->post_step)
		return ops->post_step(target);

	return ERROR_FAIL;
}

int sh_hbc_add_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	struct sh_info *sh = target_to_sh(target);
	struct sh_hbc *hbc = &sh->hbc;
	const struct sh_hbc_model_ops *ops = hbc->ops;

	if (!hbc)
		return ERROR_FAIL;

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	if (breakpoint->address > UINT32_MAX)
		return ERROR_FAIL;

	if ((breakpoint->address % 2) != 0)
		return ERROR_TARGET_UNALIGNED_ACCESS;

	LOG_TARGET_DEBUG(target, "adding hw bp at 0x%08" TARGET_PRIxADDR, breakpoint->address);

	if (ops && ops->add_breakpoint)
		return ops->add_breakpoint(target, breakpoint);

	return ERROR_FAIL;
}

int sh_hbc_remove_breakpoint(struct target *target,
	struct breakpoint *breakpoint)
{
	struct sh_info *sh = target_to_sh(target);
	const struct sh_hbc *hbc = &sh->hbc;
	const struct sh_hbc_model_ops *ops = hbc->ops;

	if (!hbc)
		return ERROR_FAIL;

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;


	LOG_TARGET_DEBUG(target, "removing hw bp at 0x%08" TARGET_PRIxADDR, breakpoint->address);

	if (ops && ops->remove_breakpoint)
		return ops->remove_breakpoint(target, breakpoint);

	return ERROR_FAIL;
}

int sh_hbc_post_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	struct sh_info *sh = target_to_sh(target);
	const struct sh_hbc *hbc = &sh->hbc;
	const struct sh_hbc_model_ops *ops = hbc->ops;

	if (!hbc)
		return ERROR_FAIL;

	LOG_TARGET_DEBUG(target, "post hw bp at 0x%08" TARGET_PRIxADDR, breakpoint->address);

	if (ops && ops->post_breakpoint)
		return ops->post_breakpoint(target, breakpoint);

	return ERROR_FAIL;
}

int sh_hbc_add_watchpoint(struct target *target, struct watchpoint *watchpoint)
{
	return 0;
}

int sh_hbc_remove_watchpoint(struct target *target, struct watchpoint *watchpoint)
{
	return 0;
}
