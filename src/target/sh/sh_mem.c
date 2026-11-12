/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <helper/log.h>

#include "sh.h"
#include "sh_mem.h"

static int sh_mem_preflight_check(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count)
{
	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	if (address > UINT32_MAX)
		return ERROR_COMMAND_ARGUMENT_OVERFLOW;

	if (address + (uint64_t)count * size > 0x100000000ULL)
		return ERROR_COMMAND_ARGUMENT_OVERFLOW;

	if (!((size == 1) || (size == 2) || (size == 4)))
		return ERROR_COMMAND_ARGUMENT_INVALID;

	if ((address % size) != 0)
		return ERROR_TARGET_UNALIGNED_ACCESS;

	return ERROR_OK;
}

static int sh_mem_hsram_flush(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint32_t hsram_end = sh->opt.hsram_base + sh->opt.hsram_size;

	/* Find the page of the last write within the hsram range. */

	target_addr_t first_addr = address;
	target_addr_t last_addr = address + size * count;

	if (first_addr < sh->opt.hsram_base)
		first_addr = sh->opt.hsram_base;

	if (last_addr > hsram_end)
		last_addr = hsram_end;

	/* Nothing to flush. All writes lands outside of HS RAM */
	if (last_addr <= first_addr)
		return ERROR_OK;

	/* Check for each affected page, then give it a read-write on the first address it
	 * encounters. */

	for (uint32_t i = sh->opt.hsram_base; i < hsram_end; i += sh->opt.hsram_page) {
		if (i < last_addr && i + sh->opt.hsram_page > first_addr) {
			LOG_TARGET_DEBUG(target, "Flushing HSRAM page 0x%08" PRIx32, i);

			uint32_t v;

			ret = sh_mon_read_memory(target, i, 4, &v);
			if (ret != ERROR_OK)
				return ret;

			ret = sh_mon_write_memory(target, i, 4, v);
			if (ret != ERROR_OK)
				return ret;
		}
	}

	return ERROR_OK;
}

int sh_mem_read(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count,
	uint8_t *buffer)
{
	int ret;

	LOG_TARGET_DEBUG(target,
		"memory read addr=0x%08" TARGET_PRIxADDR ", count=%" PRIu32,
		address,
		count);

	ret = sh_mem_preflight_check(target, address, size, count);
	if (ret != ERROR_OK)
		return ret;

	if (count == 0)
		return ERROR_OK;

	if (count == 1) {
		uint32_t val;
		ret = sh_mon_read_memory(target, address, size, &val);
		if (ret != ERROR_OK)
			return ret;

		sh_memory_store(target, buffer, size, val);
	} else {
		ret = sh_mon_read_block(target, address, size, buffer, count);
		if (ret != ERROR_OK)
			return ret;
	}

	return ERROR_OK;
}

int sh_mem_write(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count,
	const uint8_t *buffer)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target,
		"memory write addr=0x%08" TARGET_PRIxADDR ", count=%" PRIu32,
		address,
		count);

	ret = sh_mem_preflight_check(target, address, size, count);
	if (ret != ERROR_OK)
		return ret;

	if (count == 0)
		return ERROR_OK;

	if (count == 1) {
		uint32_t val = 0;
		sh_memory_load(target, buffer, size, &val);

		ret = sh_mon_write_memory(target, address, size, val);
		if (ret != ERROR_OK)
			return ret;
	} else {
		ret = sh_mon_write_block(target, address, size, buffer, count);
		if (ret != ERROR_OK)
			return ret;
	}

	if (sh->opt.has_hsram) {
		ret = sh_mem_hsram_flush(target, address, size, count);
		if (ret != ERROR_OK)
			return ret;
	}

	return ERROR_OK;
}

int sh_mem_read8(struct target *target, target_addr_t address, uint8_t *value)
{
	int ret;
	uint8_t buf[4];

	ret = sh_mem_read(target, address, 1, 1, buf);
	if (ret != ERROR_OK)
		return ret;

	*value = buf[0];

	return ERROR_OK;
}

int sh_mem_write8(struct target *target, target_addr_t address, uint8_t value)
{
	int ret;
	uint8_t buf[4] = {value, 0, 0, 0};

	ret = sh_mem_write(target, address, 1, 1, buf);
	if (ret != ERROR_OK)
		return ret;

	return ERROR_OK;
}

int sh_mem_set8(struct target *target, target_addr_t address, uint8_t mask)
{
	int ret;
	uint8_t value;

	ret = sh_mem_read8(target, address, &value);
	if (ret != ERROR_OK)
		return ret;

	value |= mask;

	return sh_mem_write8(target, address, value);
}

int sh_mem_clear8(struct target *target, target_addr_t address, uint8_t mask)
{
	int ret;
	uint8_t value;

	ret = sh_mem_read8(target, address, &value);
	if (ret != ERROR_OK)
		return ret;

	value &= ~mask;

	return sh_mem_write8(target, address, value);
}

int sh_mem_read16(struct target *target, target_addr_t address, uint16_t *value)
{
	int ret;
	uint8_t buf[4];

	ret = sh_mem_read(target, address, 2, 1, buf);
	if (ret != ERROR_OK)
		return ret;

	*value = target_buffer_get_u16(target, buf);

	return ERROR_OK;
}

int sh_mem_write16(struct target *target, target_addr_t address, uint16_t value)
{
	int ret;
	uint8_t buf[4];

	target_buffer_set_u16(target, buf, value);

	ret = sh_mem_write(target, address, 2, 1, buf);
	if (ret != ERROR_OK)
		return ret;

	return ERROR_OK;
}

int sh_mem_set16(struct target *target, target_addr_t address, uint16_t mask)
{
	int ret;
	uint16_t value;

	ret = sh_mem_read16(target, address, &value);
	if (ret != ERROR_OK)
		return ret;

	value |= mask;

	return sh_mem_write16(target, address, value);
}

int sh_mem_clear16(struct target *target, target_addr_t address, uint16_t mask)
{
	int ret;
	uint16_t value;

	ret = sh_mem_read16(target, address, &value);
	if (ret != ERROR_OK)
		return ret;

	value &= ~mask;

	return sh_mem_write16(target, address, value);
}

int sh_mem_read32(struct target *target, target_addr_t address, uint32_t *value)
{
	int ret;
	uint8_t buf[4];

	ret = sh_mem_read(target, address, 4, 1, buf);
	if (ret != ERROR_OK)
		return ret;

	*value = target_buffer_get_u32(target, buf);

	return ERROR_OK;
}

int sh_mem_write32(struct target *target, target_addr_t address, uint32_t value)
{
	int ret;
	uint8_t buf[4];

	target_buffer_set_u32(target, buf, value);

	ret = sh_mem_write(target, address, 4, 1, buf);
	if (ret != ERROR_OK)
		return ret;

	return ERROR_OK;
}

int sh_mem_set32(struct target *target, target_addr_t address, uint32_t mask)
{
	int ret;
	uint32_t value;

	ret = sh_mem_read32(target, address, &value);
	if (ret != ERROR_OK)
		return ret;

	value |= mask;

	return sh_mem_write32(target, address, value);
}

int sh_mem_clear32(struct target *target, target_addr_t address, uint32_t mask)
{
	int ret;
	uint32_t value;

	ret = sh_mem_read32(target, address, &value);
	if (ret != ERROR_OK)
		return ret;

	value &= ~mask;

	return sh_mem_write32(target, address, value);
}
