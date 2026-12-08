/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_TARGET_SH_SH_UDI_H
#define OPENOCD_TARGET_SH_SH_UDI_H

#include <stdint.h>

#include <jtag/jtag.h>

struct sh_udi {
	struct jtag_tap *tap;

	bool tunnel;
	uint32_t tunnel_ir;

	uint32_t timeout_ms;
};

int sh_udi_init(struct sh_udi *udi, struct jtag_tap *tap, uint32_t timeout_ms);
int sh_udi_set_tunnel(struct sh_udi *udi, bool enabled, uint32_t ir);
int sh_udi_exchange_data(struct sh_udi *udi, uint32_t out, uint32_t *in);
int sh_udi_exchange_data_nowait(struct sh_udi *udi, uint32_t out, uint32_t *in);
int sh_udi_recover(struct sh_udi *udi);
int sh_udi_reset_negate(struct sh_udi *udi);
int sh_udi_reset_assert(struct sh_udi *udi);
int sh_udi_bypass(struct sh_udi *udi);
int sh_udi_idcode(struct sh_udi *udi, uint32_t *idcode);
int sh_udi_ase_load_start(struct sh_udi *udi);
int sh_udi_ase_load_end(struct sh_udi *udi);
int sh_udi_interrupt(struct sh_udi *udi);
int sh_udi_break(struct sh_udi *udi);
int sh_udi_break_forced(struct sh_udi *udi);

#endif	/* OPENOCD_TARGET_SH_SH_UDI_H */
