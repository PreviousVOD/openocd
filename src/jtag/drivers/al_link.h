/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifndef OPENOCD_JTAG_DRIVERS_AL_LINK_H
#define OPENOCD_JTAG_DRIVERS_AL_LINK_H

#include <stdint.h>

#define AL_LINK_BLOCK_SIZE 512

int al_link_usb_init(void);
int al_link_usb_quit(void);
int al_link_usb_set_speed(uint8_t speed_code);

/* Exchange 1..AL_LINK_BLOCK_SIZE encoded JTAG cycles in place. The
 * transport pads a short block and returns one sample byte per real cycle. */
int al_link_exchange(uint8_t *cycles, unsigned int num_cycles);

#endif	/* OPENOCD_JTAG_DRIVERS_AL_LINK_H */
