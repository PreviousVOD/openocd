// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Anlogic USB-JTAG-Cable v1. Queue handling adapted from Chi Zhao's
 * AL-LINK driver in AnlogicInfo/al_openocd, commit 511e0967c7b1.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/binarybuffer.h>
#include <jtag/interface.h>
#include <jtag/commands.h>
#include "al_link.h"

/* One capture describes the part of a scan field contained in this block. */
struct al_link_capture {
	const struct scan_field *field;
	unsigned int first_bit;
	uint16_t first_cycle;
	uint16_t num_bits;
};

struct al_link_batch {
	uint8_t cycles[AL_LINK_BLOCK_SIZE];
	/* A block can contain up to one single-bit field per cycle. */
	struct al_link_capture captures[AL_LINK_BLOCK_SIZE];
	unsigned int num_cycles;
	unsigned int num_captures;
	/* A scan byte can straddle two consecutive blocks. */
	uint8_t partial_tdo;
	enum tap_state state;
};

/* Each nibble drives TMS (bit 0), TDI (bit 1) and TCK (bit 2).
 * The low nibble sets up the pins, the high nibble raises TCK. */
static uint8_t al_link_encode_cycle(bool tms, bool tdi)
{
	uint8_t pins = (tms ? 0x01 : 0) | (tdi ? 0x02 : 0);
	return pins | ((pins | 0x04) << 4);
}

static void al_link_read_capture(struct al_link_batch *batch, const struct al_link_capture *capture)
{
	const struct scan_field *field = capture->field;

	for (unsigned int i = 0; i < capture->num_bits; i++) {
		unsigned int bit = capture->first_bit + i;
		if (batch->cycles[capture->first_cycle + i] & 0x10)
			batch->partial_tdo |= 1U << (bit % 8);
		if (bit % 8 == 7 || bit == field->num_bits - 1) {
			field->in_value[bit / 8] = batch->partial_tdo;
			batch->partial_tdo = 0;
		}
	}
}

static int al_link_flush(struct al_link_batch *batch)
{
	if (!batch->num_cycles)
		return ERROR_OK;

	int retval = al_link_exchange(batch->cycles, batch->num_cycles);
	if (retval != ERROR_OK) {
		/* Part of the block may already have reached the TAP. */
		tap_set_state(TAP_INVALID);
		return retval;
	}

	for (unsigned int i = 0; i < batch->num_captures; i++)
		al_link_read_capture(batch, &batch->captures[i]);

	tap_set_state(batch->state);
	if (tap_is_state_stable(batch->state))
		tap_set_end_state(batch->state);
	batch->num_cycles = 0;
	batch->num_captures = 0;
	return ERROR_OK;
}

static int al_link_make_room(struct al_link_batch *batch)
{
	if (batch->num_cycles == AL_LINK_BLOCK_SIZE)
		return al_link_flush(batch);
	return ERROR_OK;
}

static int al_link_tms(struct al_link_batch *batch, const uint8_t *bits,
	unsigned int num_bits, unsigned int skip)
{
	for (unsigned int i = skip; i < num_bits; i++) {
		int retval = al_link_make_room(batch);
		if (retval != ERROR_OK)
			return retval;
		bool tms = buf_get_u32(bits, i, 1);
		batch->cycles[batch->num_cycles++] = al_link_encode_cycle(tms, false);
		if (batch->state != TAP_INVALID)
			batch->state = tap_state_transition(batch->state, tms);
	}
	return ERROR_OK;
}

static int al_link_state_move(struct al_link_batch *batch, enum tap_state from,
	enum tap_state to, unsigned int skip)
{
	if (!tap_is_state_stable(from) || !tap_is_state_stable(to))
		return ERROR_JTAG_NOT_STABLE_STATE;
	if (from == to)
		return ERROR_OK;

	uint8_t tms = tap_get_tms_path(from, to);
	return al_link_tms(batch, &tms, tap_get_tms_path_len(from, to), skip);
}

static int al_link_pathmove(struct al_link_batch *batch, const struct pathmove_command *cmd)
{
	for (unsigned int i = 0; i < cmd->num_states; i++) {
		if (batch->state == TAP_INVALID || !tap_is_state_next(batch->state, cmd->path[i])) {
			LOG_ERROR("AL-LINK: invalid TAP transition from %s to %s",
				tap_state_name(batch->state), tap_state_name(cmd->path[i]));
			return ERROR_JTAG_STATE_INVALID;
		}
		uint8_t tms = tap_state_transition(batch->state, true) == cmd->path[i];
		int retval = al_link_tms(batch, &tms, 1, 0);
		if (retval != ERROR_OK)
			return retval;
	}
	return ERROR_OK;
}

static int al_link_stableclocks(struct al_link_batch *batch, unsigned int num_cycles)
{
	if (!tap_is_state_stable(batch->state))
		return ERROR_JTAG_NOT_STABLE_STATE;

	uint8_t cycle = al_link_encode_cycle(batch->state == TAP_RESET, false);
	while (num_cycles) {
		int retval = al_link_make_room(batch);
		if (retval != ERROR_OK)
			return retval;
		unsigned int count = MIN(num_cycles, AL_LINK_BLOCK_SIZE - batch->num_cycles);
		memset(batch->cycles + batch->num_cycles, cycle, count);
		batch->num_cycles += count;
		num_cycles -= count;
	}
	return ERROR_OK;
}

static int al_link_runtest(struct al_link_batch *batch, const struct runtest_command *cmd)
{
	if (!tap_is_state_stable(cmd->end_state))
		return ERROR_JTAG_NOT_STABLE_STATE;
	int retval = al_link_state_move(batch, batch->state, TAP_IDLE, 0);
	if (retval != ERROR_OK)
		return retval;
	retval = al_link_stableclocks(batch, cmd->num_cycles);
	if (retval != ERROR_OK)
		return retval;
	return al_link_state_move(batch, TAP_IDLE, cmd->end_state, 0);
}

static int al_link_scan_field(struct al_link_batch *batch, const struct scan_field *field,
	bool leave_shift)
{
	unsigned int bit = 0;
	while (bit < field->num_bits) {
		int retval = al_link_make_room(batch);
		if (retval != ERROR_OK)
			return retval;
		unsigned int count = MIN(field->num_bits - bit,
				AL_LINK_BLOCK_SIZE - batch->num_cycles);
		if (field->in_value) {
			struct al_link_capture *capture = &batch->captures[batch->num_captures++];
			capture->field = field;
			capture->first_bit = bit;
			capture->first_cycle = batch->num_cycles;
			capture->num_bits = count;
		}
		for (unsigned int i = 0; i < count; i++, bit++) {
			bool tdi = field->out_value && buf_get_u32(field->out_value, bit, 1);
			bool tms = leave_shift && bit == field->num_bits - 1;
			batch->cycles[batch->num_cycles++] = al_link_encode_cycle(tms, tdi);
		}
	}
	if (leave_shift)
		batch->state = tap_state_transition(batch->state, true);
	return ERROR_OK;
}

static int al_link_scan(struct al_link_batch *batch, const struct scan_command *cmd)
{
	unsigned int fields = cmd->num_fields;
	while (fields && !cmd->fields[fields - 1].num_bits)
		fields--;
	if (!fields)
		return ERROR_OK;
	if (!tap_is_state_stable(cmd->end_state))
		return ERROR_JTAG_NOT_STABLE_STATE;

	enum tap_state shift = cmd->ir_scan ? TAP_IRSHIFT : TAP_DRSHIFT;
	int retval = al_link_state_move(batch, batch->state, shift, 0);
	if (retval != ERROR_OK)
		return retval;
	for (unsigned int i = 0; i < fields; i++) {
		bool leave_shift = i == fields - 1 && cmd->end_state != shift;
		retval = al_link_scan_field(batch, &cmd->fields[i], leave_shift);
		if (retval != ERROR_OK)
			return retval;
	}

	/* When leaving SHIFT, the final data bit already clocked the first edge. */
	return al_link_state_move(batch, shift, cmd->end_state, 1);
}

static int al_link_tlr_reset(struct al_link_batch *batch, enum tap_state end_state)
{
	if (!tap_is_state_stable(end_state))
		return ERROR_JTAG_NOT_STABLE_STATE;

	/* Five TMS-high clocks reach RESET from any physical TAP state. */
	const uint8_t tms = 0x1f;
	int retval = al_link_tms(batch, &tms, 5, 0);
	if (retval != ERROR_OK)
		return retval;
	batch->state = TAP_RESET;
	return al_link_state_move(batch, TAP_RESET, end_state, 0);
}

static int al_link_reset(int trst, int srst)
{
	if (trst == 1 || srst == 1) {
		LOG_ERROR("AL-LINK v1 has no physical reset outputs. Use 'reset_config none'.");
		return ERROR_JTAG_NOT_IMPLEMENTED;
	}
	return ERROR_OK;
}

static int al_link_execute_queue(struct jtag_command *cmd_queue)
{
	struct al_link_batch batch = { .state = tap_get_state() };

	for (struct jtag_command *cmd = cmd_queue; cmd; cmd = cmd->next) {
		int retval;
		switch (cmd->type) {
		case JTAG_TLR_RESET:
			retval = al_link_tlr_reset(&batch, cmd->cmd.statemove->end_state);
			break;
		case JTAG_RUNTEST:
			retval = al_link_runtest(&batch, cmd->cmd.runtest);
			break;
		case JTAG_STABLECLOCKS:
			retval = al_link_stableclocks(&batch,
					cmd->cmd.stableclocks->num_cycles);
			break;
		case JTAG_SCAN:
			retval = al_link_scan(&batch, cmd->cmd.scan);
			break;
		case JTAG_PATHMOVE:
			retval = al_link_pathmove(&batch, cmd->cmd.pathmove);
			break;
		case JTAG_TMS:
			retval = al_link_tms(&batch,
					cmd->cmd.tms->bits,
					cmd->cmd.tms->num_bits,
					0);
			break;
		case JTAG_SLEEP:
			retval = al_link_flush(&batch);
			if (retval == ERROR_OK)
				jtag_sleep(cmd->cmd.sleep->us);
			break;
		case JTAG_RESET:
			retval = al_link_reset(cmd->cmd.reset->trst, cmd->cmd.reset->srst);
			break;
		default:
			LOG_ERROR("AL-LINK: unsupported JTAG command %d", cmd->type);
			return ERROR_JTAG_QUEUE_FAILED;
		}
		if (retval != ERROR_OK)
			return retval;
	}
	return al_link_flush(&batch);
}

/* V1 clock codes from openFPGALoader's anlogicCable.cpp, fastest first. */
static const struct {
	int khz;
	uint8_t code;
} al_link_speeds[] = {
	{ 6000, 0x00 },
	{ 3000, 0x04 },
	{ 2000, 0x08 },
	{ 1000, 0x14 },
	{  600, 0x24 },
	{  400, 0x38 },
	{  200, 0x70 },
	{  100, 0xe8 },
	{   90, 0xff },
};

static int al_link_khz(int khz, int *speed)
{
	if (khz == 0) {
		LOG_DEBUG("AL-LINK v1 does not support adaptive clocking");
		return ERROR_JTAG_NOT_IMPLEMENTED;
	}
	for (unsigned int i = 0; i < ARRAY_SIZE(al_link_speeds); i++) {
		if (khz >= al_link_speeds[i].khz) {
			*speed = al_link_speeds[i].code;
			return ERROR_OK;
		}
	}
	LOG_ERROR("AL-LINK v1 requires a JTAG clock of at least 90 kHz");
	return ERROR_COMMAND_ARGUMENT_INVALID;
}

static int al_link_speed_div(int speed, int *khz)
{
	for (unsigned int i = 0; i < ARRAY_SIZE(al_link_speeds); i++) {
		if (speed == al_link_speeds[i].code) {
			*khz = al_link_speeds[i].khz;
			return ERROR_OK;
		}
	}
	return ERROR_COMMAND_ARGUMENT_INVALID;
}

static struct jtag_interface al_link_interface = {
	.supported = DEBUG_CAP_TMS_SEQ,
	.execute_queue = al_link_execute_queue,
};

struct adapter_driver al_link_adapter_driver = {
	.name = "al_link",
	.transport_ids = TRANSPORT_JTAG,
	.transport_preferred_id = TRANSPORT_JTAG,
	.init = al_link_usb_init,
	.quit = al_link_usb_quit,
	.reset = al_link_reset,
	.speed = al_link_usb_set_speed,
	.khz = al_link_khz,
	.speed_div = al_link_speed_div,
	.jtag_ops = &al_link_interface,
};
