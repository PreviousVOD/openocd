/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_H
#define OPENOCD_TARGET_SH_SH_H

#include "sh_mon.h"
#include "sh_udi.h"

#define SH_OPT_FAMILY_MAX 4

struct sh_opt {
	char *monitor;
	union {
		uint32_t u;
		struct {
			uint32_t family : 4;
			uint32_t loader : 4;
			uint32_t packer : 2;
		};
	} ase_boot;
	uint32_t ase_break;
	struct {
		bool gs;
		bool sh2a;
		bool fs;
		bool fg;
		/* TODO: Add more architectures */
	} reg_list;
};

struct sh_info {
	struct sh_opt opt;
	struct sh_udi udi;

	uint32_t timeout_ms;
};

struct sh_info *target_to_sh(struct target *target);
void sh_memory_store(struct target *target, uint8_t *buffer, uint32_t size,
		     uint32_t value);
void sh_memory_load(struct target *target, const uint8_t *buffer, uint32_t size,
		    uint32_t *value);

#endif /* OPENOCD_TARGET_SH_SH_H */