/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_HBC_H
#define OPENOCD_TARGET_SH_SH_HBC_H

/* HBC = ASE hardware break controller. */

enum sh_hbc_type {
	SH_HBC_SH2,
	SH_HBC_SH2F,
	SH_HBC_SH2A,
	SH_HBC_SH2AD,
	SH_HBC_SH3,
	SH_HBC_SH4,
	SH_HBC_SH4A,
	SH_HBC_INVALID,
};

struct sh_hbc {
	uint32_t addr;
	const struct sh_hbc_model_ops *ops;
	struct sh_hbc_model_state *state;
};

int sh_hbc_configure(struct target *target, uint32_t type, uint32_t addr);
int sh_hbc_init(struct target *target);
int sh_hbc_valid(struct target *target);
int sh_hbc_step(struct target *target);
int sh_hbc_post_step(struct target *target);
int sh_hbc_add_breakpoint(struct target *target, struct breakpoint *breakpoint);
int sh_hbc_remove_breakpoint(struct target *target, struct breakpoint *breakpoint);
int sh_hbc_post_breakpoint(struct target *target, struct breakpoint *breakpoint);
int sh_hbc_add_watchpoint(struct target *target, struct watchpoint *watchpoint);
int sh_hbc_remove_watchpoint(struct target *target, struct watchpoint *watchpoint);
int sh_hbc_post_watchpoint(struct target *target, struct watchpoint *watchpoint);

#endif	/* OPENOCD_TARGET_SH_SH_HBC_H */
