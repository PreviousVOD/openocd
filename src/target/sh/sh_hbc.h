/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_HBC_H
#define OPENOCD_TARGET_SH_SH_HBC_H

/* HBC = ASE hardware break controller. */

int sh_hbc_add_breakpoint(struct target *target, struct breakpoint *breakpoint);
int sh_hbc_add_watchpoint(struct target *target, struct watchpoint *watchpoint);
int sh_hbc_remove_breakpoint(struct target *target, struct breakpoint *breakpoint);
int sh_hbc_remove_watchpoint(struct target *target, struct watchpoint *watchpoint);

#endif	/* OPENOCD_TARGET_SH_SH_HBC_H */
