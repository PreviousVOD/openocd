/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_REG_H
#define OPENOCD_TARGET_SH_SH_REG_H

int sh_reg_setup_cache(struct target *target);
int sh_reg_build_gdb_list_all(struct target *target, struct reg ***reg_list, int *reg_list_size);
int sh_reg_build_gdb_list_general(struct target *target, struct reg ***reg_list,
	int *reg_list_size);
int sh_reg_set_pc(struct target *target, uint32_t pc);
int sh_reg_get_pc(struct target *target, uint32_t *pc);
int sh_reg_set_sp(struct target *target, uint32_t sp);
int sh_reg_get_sp(struct target *target, uint32_t *sp);
int sh_reg_get_sr(struct target *target, uint32_t *sr);

#endif	/* OPENOCD_TARGET_SH_SH_REG_H */
