/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_HBC_DEF_H
#define OPENOCD_TARGET_SH_SH_HBC_DEF_H

struct sh_hbc_model_ops {
	int (*init)(struct target *target);
	int (*step)(struct target *target);
	int (*post_step)(struct target *target);
	int (*add_breakpoint)(struct target *target, struct breakpoint *breakpoint);
	int (*remove_breakpoint)(struct target *target, struct breakpoint *breakpoint);
	int (*post_breakpoint)(struct target *target, struct breakpoint *breakpoint);
};

int sh_hbc_reg_write32(struct target *target, uint32_t addr, uint32_t value);
int sh_hbc_reg_read32(struct target *target, uint32_t addr, uint32_t *value);
int sh_hbc_reg_set32(struct target *target, uint32_t addr, uint32_t mask);
int sh_hbc_reg_clear32(struct target *target, uint32_t addr, uint32_t mask);

#endif /* OPENOCD_TARGET_SH_SH_HBC_DEF_H */