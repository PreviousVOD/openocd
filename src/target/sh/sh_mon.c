/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/log.h>
#include <helper/time_support.h>

#include "sh.h"
#include "sh_mon.h"

#define SH_MON_MAGIC_BREAK_VAL  0x42524B00
#define SH_MON_MAGIC_BREAK_MSK  0xFFFFFF00

#define SH_MON_MAGIC_VER_VAL    0x54470000
#define SH_MON_MAGIC_VER_MSK    0xFFFF0000

#define SH_MON_CMD_GET_VERSION          0U
#define SH_MON_CMD_WRITE_MEMORY         1U
#define SH_MON_CMD_READ_MEMORY          2U
#define SH_MON_CMD_WRITE_MEMORY_BLOCK   3U
#define SH_MON_CMD_READ_MEMORY_BLOCK    4U
#define SH_MON_CMD_WRITE_CORE_REG       5U
#define SH_MON_CMD_READ_CORE_REG        6U
#define SH_MON_CMD_EXEC_INSN            7U
#define SH_MON_CMD_EXEC_SEQ             8U
#define SH_MON_CMD_GO                   9U

#define SH_MON_CMD_ENCODE(cmd, param)   ((uint32_t)((param << 24U) | (SH_MON_CMD_ ## cmd << 16U)))
#define SH_MON_MAX_REG_COUNT            24

static inline uint8_t sh_mon_size_to_param(struct target *target, uint32_t size)
{
	switch (size) {
		case 1:
			return 0;

		case 2:
			return 1;

		case 4:
			return 2;

		default:
			return 0xFF;
	}
}

int sh_mon_break_check(struct target *target, enum sh_mon_break_reason *reason, uint32_t timeout_ms)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	int64_t time_start = timeval_ms();
	uint32_t marker;
	bool got_break = false;

	/* Check only once if timeout_ms = 0 */

	do {
		ret = sh_udi_exchange_data_nowait(&sh->udi, 0x00000000, &marker);
		if (ret != ERROR_OK)
			return ret;

		if ((marker & SH_MON_MAGIC_BREAK_MSK) ==
			SH_MON_MAGIC_BREAK_VAL) {
			got_break = true;
			break;
		}

	} while (timeval_ms() < (time_start + timeout_ms));

	if (!got_break)
		return ERROR_TARGET_TIMEOUT;

	LOG_TARGET_DEBUG(target, "monitor break reached, marker=0x%08" PRIx32, marker);

	if (reason)
		*reason = marker & 0xFFU;

	return 0;
}

int sh_mon_get_version(struct target *target, uint32_t *ver)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	uint32_t version;

	int count = 0;
	do {
		ret = sh_udi_exchange_data_nowait(&sh->udi,
				SH_MON_CMD_ENCODE(GET_VERSION, 0),
				&version);
		if (ret != ERROR_OK)
			return ret;

		count++;
		if (count > 8)
			return ERROR_FAIL;
	} while ((version & SH_MON_MAGIC_VER_MSK) != SH_MON_MAGIC_VER_VAL);

	*ver = version;

	return 0;
}

int sh_mon_write_memory(struct target *target, uint32_t addr, uint8_t size, uint32_t val)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	const uint8_t wr_param = sh_mon_size_to_param(target, size);

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(WRITE_MEMORY, wr_param), NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, addr, NULL);
	if (ret != ERROR_OK)
		return ret;

	return sh_udi_exchange_data(&sh->udi, val, NULL);
}

int sh_mon_read_memory(struct target *target, uint32_t addr, uint8_t size, uint32_t *val)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	const uint8_t rd_param = sh_mon_size_to_param(target, size);

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(READ_MEMORY, rd_param), NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, addr, NULL);
	if (ret != ERROR_OK)
		return ret;

	return sh_udi_exchange_data(&sh->udi, 0, val);
}

int sh_mon_write_block(struct target *target,
	uint32_t addr,
	uint8_t size,
	const uint8_t *buffer,
	uint32_t count)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	const uint8_t wr_param = sh_mon_size_to_param(target, size);
	const uint32_t addr_end = addr + size * (count - 1);

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(WRITE_MEMORY_BLOCK, wr_param), NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, addr, NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, addr_end, NULL);
	if (ret != ERROR_OK)
		return ret;

	uint32_t d;
	for (uint32_t i = 0; i < count; i++) {
		sh_memory_load(target, &buffer[i * size], size, &d);

		ret = sh_udi_exchange_data(&sh->udi, d, NULL);
		if (ret != ERROR_OK)
			return ret;
	}

	return 0;
}

int sh_mon_read_block(struct target *target,
	uint32_t addr,
	uint8_t size,
	uint8_t *buffer,
	uint32_t count)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	const uint8_t rd_param = sh_mon_size_to_param(target, size);
	const uint32_t addr_end = addr + size * (count - 1);

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(READ_MEMORY_BLOCK, rd_param), NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, addr, NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, addr_end, NULL);
	if (ret != ERROR_OK)
		return ret;

	uint32_t d;
	for (uint32_t i = 0; i < count; i++) {
		ret = sh_udi_exchange_data(&sh->udi, 0, &d);
		if (ret != ERROR_OK)
			return ret;

		sh_memory_store(target, &buffer[i * size], size, d);
	}

	return 0;
}

int sh_mon_write_core_reg(struct target *target, uint32_t index, uint32_t value)
{
	/* Note:
	 * these commands are limited to registers which is
	 * stacked on memory context of the monitor itself ('baseline / GS').
	 *
	 * The monitor modifies the stack and effectively
	 * modifies the core registers when returning from monitor.
	 */

	int ret;
	struct sh_info *sh = target_to_sh(target);

	if (index >= SH_MON_MAX_REG_COUNT)
		return ERROR_COMMAND_ARGUMENT_INVALID;

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(WRITE_CORE_REG, index), NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, value, NULL);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

int sh_mon_read_core_reg(struct target *target, uint32_t index, uint32_t *value)
{
	/* See comments above. */

	int ret;
	struct sh_info *sh = target_to_sh(target);

	if (index >= SH_MON_MAX_REG_COUNT)
		return ERROR_COMMAND_ARGUMENT_INVALID;

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(READ_CORE_REG, index), NULL);
	if (ret != ERROR_OK)
		return ret;

	return sh_udi_exchange_data(&sh->udi, 0, value);
}

int sh_mon_exec_insn(struct target *target, uint16_t opcode, uint32_t out,
	uint32_t *in)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(EXEC_INSN, 0), NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, (uint32_t)opcode << 16, NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, out, NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, 0, in);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

int sh_mon_exec_seq(struct target *target,
	const uint16_t *opcodes,
	uint32_t count,
	uint32_t out,
	uint32_t *in)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	ret = sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(EXEC_SEQ, count), NULL);
	if (ret != ERROR_OK)
		return ret;

	for (uint32_t i = 0; i < count; i++) {
		ret = sh_udi_exchange_data(&sh->udi, (uint32_t)opcodes[i] << 16, NULL);
		if (ret != ERROR_OK)
			return ret;
	}

	ret = sh_udi_exchange_data(&sh->udi, out, NULL);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_udi_exchange_data(&sh->udi, 0, in);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

int sh_mon_go(struct target *target)
{
	struct sh_info *sh = target_to_sh(target);

	return sh_udi_exchange_data(&sh->udi, SH_MON_CMD_ENCODE(GO, 0), NULL);
}
