/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/binarybuffer.h>
#include <helper/time_support.h>

#include "sh_udi.h"

/* Tunneled access types */
#define SH_UDI_TUNNEL_TYPE_IR 0
#define SH_UDI_TUNNEL_TYPE_DR 1

/* Boundary scan mode or boundary scan TAP */
#define SH_UDI_BSIR_LENGTH      4
#define SH_UDI_BSDR_LENGTH      32

#define SH_UDI_BSIR_OPC_EXTEST          0x00	/* BSIR - EXTEST */
#define SH_UDI_BSIR_OPC_ASE_SWITCH      0x03	/* BSIR - Switch to ASE mode - Certain SH-2A */
#define SH_UDI_BSIR_OPC_SAMPLE_PRELOAD  0x04	/* BSIR - SAMPLE / PRELOAD */
#define SH_UDI_BSIR_OPC_CLAMP           0x06	/* BSIR - CLAMP */
#define SH_UDI_BSIR_OPC_HIGHZ           0x07	/* BSIR - High-Z */
#define SH_UDI_BSIR_OPC_IDCODE          0x0E	/* BSIR - IDCODE */
#define SH_UDI_BSIR_OPC_BYPASS          0x0F	/* BSIR - BYPASS*/

/* H-UDI ASE mode */
#define SH_UDI_SDIR_LENGTH      16
#define SH_UDI_SDDR_LENGTH      32
#define SH_UDI_SDSR_LENGTH      3
#define SH_UDI_SDIR_ENCODE(x)   (((SH_UDI_SDIR_OPC_ ## x) << 12) | 0x0FFD)

#define SH_UDI_SDIR_OPC_SLEEP_RECOVER   0x01	/* SDIR - Recover from sleep mode - certain SH-3 */
#define SH_UDI_SDIR_OPC_ASE_LOAD        0x05	/* SDIR - Load binary to ASE memory address */
#define SH_UDI_SDIR_OPC_RST_NEGATE      0x06	/* SDIR - Release H-UDI reset */
#define SH_UDI_SDIR_OPC_RST_ASSERT      0x07	/* SDIR - Assert H-UDI reset */
#define SH_UDI_SDIR_OPC_ASE_BOOT        0x08	/* SDIR - Boot ASE monitor */
#define SH_UDI_SDIR_OPC_IRQ             0x0B	/* SDIR - Trigger an H-UDI interrupt */
#define SH_UDI_SDIR_OPC_BREAK           0x0C	/* SDIR - Trigger an H-UDI break (to ASE monitor) */
#define SH_UDI_SDIR_OPC_BREAK_FORCED    0x0D	/* SDIR - Forced H-UDI break - SH-2 only */
#define SH_UDI_SDIR_OPC_IDCODE          0x0E	/* SDIR - IDCODE, seems same as BS mode*/
#define SH_UDI_SDIR_OPC_BYPASS          0x0F	/* SDIR - BYPASS */

static int sh_udi_direct_write_ir(struct sh_udi *udi, uint16_t out, uint32_t *in)
{
	int ret;
	struct scan_field f = {0};
	uint8_t ir_o[4];
	uint8_t ir_i[4];

	buf_set_u32(ir_o, 0, SH_UDI_SDIR_LENGTH, out);

	f.num_bits = SH_UDI_SDIR_LENGTH;
	f.out_value = ir_o;

	if (in != NULL)
		f.in_value = ir_i;

	jtag_add_ir_scan(udi->tap, &f, TAP_IDLE);

	ret = jtag_execute_queue();
	if (ret != ERROR_OK)
		return ret;

	if (in != NULL)
		*in = buf_get_u32(ir_i, 0, SH_UDI_SDIR_LENGTH);

	return 0;
}

static int sh_udi_direct_shift_dr(struct sh_udi *udi, uint32_t out, uint32_t *in)
{
	int ret;
	struct scan_field f = {0};
	uint8_t dr_i[4];
	uint8_t dr_o[4];

	buf_set_u32(dr_o, 0, SH_UDI_SDDR_LENGTH, out);

	f.num_bits = SH_UDI_SDDR_LENGTH;
	f.out_value = dr_o;

	if (in != NULL)
		f.in_value = dr_i;

	jtag_add_dr_scan(udi->tap, 1, &f, TAP_IDLE);

	ret = jtag_execute_queue();
	if (ret != ERROR_OK)
		return ret;

	if (in != NULL)
		*in = buf_get_u32(dr_i, 0, SH_UDI_SDDR_LENGTH);

	return 0;
}

static int sh_udi_direct_read_sr(struct sh_udi *udi, uint8_t *sr_i)
{
	int ret;
	struct scan_field f = {0};
	uint8_t sr_o = 0x00;

	/* SR is muxed with DR, shift 3 bit is enough for us. */

	f.num_bits = SH_UDI_SDSR_LENGTH;
	f.in_value = sr_i;
	f.out_value = &sr_o;

	jtag_add_dr_scan(udi->tap, 1, &f, TAP_IDLE);

	ret = jtag_execute_queue();
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

static int sh_udi_tunnel_scan(struct sh_udi *udi,
	int type,
	uint32_t width,
	uint32_t out,
	uint32_t *in)
{
	uint8_t select_out[4] = {0};
	uint8_t select_in[4] = {0};

	unsigned int irlen = udi->tap->ir_length;

	if (irlen == 0 || irlen > 32)
		return ERROR_COMMAND_ARGUMENT_INVALID;

	if (irlen < 32 && (udi->tunnel_ir >> irlen) != 0)
		return ERROR_COMMAND_ARGUMENT_INVALID;

	struct scan_field select = {
		.num_bits = udi->tap->ir_length,
		.out_value = select_out,
		.in_value = select_in,
	};

	uint8_t tx[DIV_ROUND_UP(SH_UDI_SDDR_LENGTH + 12, 8)] = {0};
	uint8_t rx[DIV_ROUND_UP(SH_UDI_SDDR_LENGTH + 12, 8)] = {0};

	struct scan_field frame = {
		.num_bits = width + 12,
		.out_value = tx,
		.in_value = in ? rx : NULL,
	};

	buf_set_u32(select_out, 0, select.num_bits, udi->tunnel_ir);

	tx[0] = (width << 1) | type;

	buf_set_u32(tx, 8, width, out);

	jtag_add_ir_scan(udi->tap, &select, TAP_IDLE);
	jtag_add_dr_scan(udi->tap, 1, &frame, TAP_IDLE);

	int ret = jtag_execute_queue();
	if (ret == ERROR_OK && in)
		*in = buf_get_u32(rx, 9, width);

	return ret;
}

static int sh_udi_tunnel_write_ir(struct sh_udi *udi, uint16_t out, uint32_t *in)
{
	return sh_udi_tunnel_scan(udi, SH_UDI_TUNNEL_TYPE_IR, SH_UDI_SDIR_LENGTH, out, in);
}

static int sh_udi_tunnel_shift_dr(struct sh_udi *udi, uint32_t out, uint32_t *in)
{
	return sh_udi_tunnel_scan(udi, SH_UDI_TUNNEL_TYPE_DR, SH_UDI_SDDR_LENGTH, out, in);
}

static int sh_udi_tunnel_read_sr(struct sh_udi *udi, uint8_t *sr_i)
{
	uint32_t sr;

	int ret = sh_udi_tunnel_scan(udi, SH_UDI_TUNNEL_TYPE_DR, SH_UDI_SDSR_LENGTH, 0, &sr);
	if (ret == ERROR_OK)
		*sr_i = (uint8_t)sr;

	return ret;
}

static int sh_udi_write_ir(struct sh_udi *udi, uint16_t out, uint32_t *in)
{
	if (udi->tunnel)
		return sh_udi_tunnel_write_ir(udi, out, in);

	return sh_udi_direct_write_ir(udi, out, in);
}

static int sh_udi_shift_dr(struct sh_udi *udi, uint32_t out, uint32_t *in)
{
	if (udi->tunnel)
		return sh_udi_tunnel_shift_dr(udi, out, in);

	return sh_udi_direct_shift_dr(udi, out, in);
}

static int sh_udi_read_sr(struct sh_udi *udi, uint8_t *sr_i)
{
	if (udi->tunnel)
		return sh_udi_tunnel_read_sr(udi, sr_i);

	return sh_udi_direct_read_sr(udi, sr_i);
}

static int sh_udi_poll_busy(struct sh_udi *udi)
{
	int ret;
	uint8_t sr;

	int64_t time_start = timeval_ms();

	do
	{
		ret = sh_udi_read_sr(udi, &sr);
		if (ret != ERROR_OK)
			return ret;

		if (timeval_ms() - time_start > udi->timeout_ms)
			return ERROR_TIMEOUT_REACHED;
	} while ((sr & 0x01) != 0x01);

	return 0;
}

int sh_udi_init(struct sh_udi *udi, struct jtag_tap *tap, uint32_t timeout_ms)
{
	if (!udi)
		return ERROR_FAIL;

	udi->tap = tap;
	udi->tunnel = false;
	udi->timeout_ms = timeout_ms;

	return 0;
}

int sh_udi_set_tunnel(struct sh_udi *udi, bool enabled, uint32_t ir)
{
	if (!udi)
		return ERROR_FAIL;

	udi->tunnel = enabled;
	udi->tunnel_ir = ir;

	return 0;
}

int sh_udi_exchange_data(struct sh_udi *udi, uint32_t out, uint32_t *in)
{
	int ret;

	ret = sh_udi_poll_busy(udi);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data_nowait(udi, out, in);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

int sh_udi_exchange_data_nowait(struct sh_udi *udi, uint32_t out, uint32_t *in)
{
	return sh_udi_shift_dr(udi, out, in);
}

int sh_udi_recover(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(SLEEP_RECOVER), NULL);
}

int sh_udi_reset_negate(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(RST_NEGATE), NULL);
}

int sh_udi_reset_assert(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(RST_ASSERT), NULL);
}

int sh_udi_bypass(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(BYPASS), NULL);
}

int sh_udi_idcode(struct sh_udi *udi, uint32_t *idcode)
{
	int ret;

	ret = sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(IDCODE), NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_shift_dr(udi, 0xFFFFFFFF, idcode);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

int sh_udi_ase_load_start(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(ASE_LOAD), NULL);
}

int sh_udi_ase_load_end(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(ASE_BOOT), NULL);
}

int sh_udi_interrupt(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(IRQ), NULL);
}

int sh_udi_break(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(BREAK), NULL);
}

int sh_udi_break_forced(struct sh_udi *udi)
{
	return sh_udi_write_ir(udi, SH_UDI_SDIR_ENCODE(BREAK_FORCED), NULL);
}
