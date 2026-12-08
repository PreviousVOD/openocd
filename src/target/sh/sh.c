/* SPDX-License-Identifier: GPL-2.0-or-later */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <assert.h>
#include <stdlib.h>
#include <time.h>

#include <helper/log.h>
#include <target/breakpoints.h>

#include "sh.h"
#include "sh_mem.h"
#include "sh_reg.h"

/* WARNING: SH architecture is bi-endian (run-time selected by MD pins), need to consider supporting
 * both. For now, only BE supported. */

#define SH_MONITOR_TIMEOUT_MS   1000
#define SH_UDI_TIMEOUT_MS       1000


struct sh_info *target_to_sh(const struct target *target)
{
	return (struct sh_info *)target->arch_info;
}

void sh_memory_store(struct target *target, uint8_t *buffer, uint32_t size,
	uint32_t value)
{
	switch (size) {
		case 1:
			buffer[0] = value;
			break;

		case 2:
			target_buffer_set_u16(target, buffer, value);
			break;

		case 4:
			target_buffer_set_u32(target, buffer, value);
			break;

		default:
			break;
	}
}

void sh_memory_load(struct target *target, const uint8_t *buffer, uint32_t size,
	uint32_t *value)
{
	switch (size) {
		case 1:
			*value = (uint32_t)buffer[0] << 24;
			break;

		case 2:
			*value = (uint32_t)target_buffer_get_u16(target, buffer) << 16;
			break;

		case 4:
			*value = target_buffer_get_u32(target, buffer);
			break;

		default:
			break;
	}
}

static int sh_soft_break_pc_adjust(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	uint32_t pc;

	ret = sh_reg_get_pc(target, &pc);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_reg_set_pc(target, pc - sh->opt.swbp_offset);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

static int sh_break_on_soft(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	if (!sh->opt.swbp_offset)
		return 0;

	LOG_TARGET_DEBUG(target,"swbp adjust pc, offs=%" PRIu32,sh->opt.swbp_offset);

	ret = sh_soft_break_pc_adjust(target);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

static int sh_break_on_hard(struct target *target)
{
	int ret;

	uint32_t pc;

	ret = sh_reg_get_pc(target, &pc);
	if (ret != ERROR_OK)
		return ret;

	struct breakpoint *breakpoint = breakpoint_find(target, pc);
	if (!breakpoint)
		return ret;

	if (breakpoint->type != BKPT_HARD)
		return ERROR_BREAKPOINT_NOT_FOUND;

	ret = sh_hbc_post_breakpoint(target, breakpoint);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

static int sh_break_check(struct target *target, uint32_t timeout_ms)
{
	int ret;

	struct sh_info *sh = target_to_sh(target);

	enum sh_mon_break_reason reason;
	enum target_event next_event;

	ret = sh_mon_break_check(target, &reason, timeout_ms);

	/* Continue if target is not halted (no breakpoint/watchpoint hit) */
	if ((timeout_ms == 0) && (ret == ERROR_TARGET_TIMEOUT))
		return 0;

	if (ret != ERROR_OK)
		return ret;

	/* Got break */

	if (target->state == TARGET_DEBUG_RUNNING)
		next_event = TARGET_EVENT_DEBUG_HALTED;
	else
		next_event = TARGET_EVENT_HALTED;

	target->state = TARGET_HALTED;

	LOG_TARGET_DEBUG(target, "break reached, reason=%d", reason);

	/* Cache SR on each break, this will be used to determine the register bank */
	ret = sh_reg_get_sr(target, &sh->sr_break);
	if (ret != ERROR_OK)
		return ret;

	switch (reason){
		case SH_MON_BREAK_SOFT: {
			target->debug_reason = DBG_REASON_BREAKPOINT;

			ret = sh_break_on_soft(target);
			if (ret != ERROR_OK)
				return ret;

			break;
		}
		case SH_MON_BREAK_HARD: {
			target->debug_reason = DBG_REASON_BREAKPOINT;

			ret = sh_break_on_hard(target);
			if (ret != ERROR_OK)
				return ret;

			break;
		}

		case SH_MON_BREAK_FORCED:
		case SH_MON_BREAK_UDI:
			target->debug_reason = DBG_REASON_DBGRQ;
			break;

		default:
			/* ??? */
			target->debug_reason = DBG_REASON_UNDEFINED;
			break;
	}


	return target_call_event_callbacks(target, next_event);
}

static int sh_poll(struct target *target)
{
	if (!target_was_examined(target))
		return ERROR_OK;

	if (target->state == TARGET_HALTED)
		return ERROR_OK;

	return sh_break_check(target, 0);
}

static const char *sh_reg_model_list[] = {
	[SH_REG_MODEL_SH]               = "sh",
	[SH_REG_MODEL_SH3]              = "sh3",
	[SH_REG_MODEL_SH3E]             = "sh3e",
	[SH_REG_MODEL_SH2E]             = "sh2e",
	[SH_REG_MODEL_SH2A]             = "sh2a",
	[SH_REG_MODEL_SH2A_NOFPU]       = "sh2a-nofpu",
	[SH_REG_MODEL_SH_DSP]           = "sh-dsp",
	[SH_REG_MODEL_SH3_DSP]          = "sh3-dsp",
	[SH_REG_MODEL_SH4]              = "sh4",
	[SH_REG_MODEL_SH4_NOFPU]        = "sh4-nofpu",
	[SH_REG_MODEL_SH4AL_DSP]        = "sh4al-dsp",
};

static const char *sh_hbc_model_list[] = {
	[SH_HBC_SH2]    = "sh2",
	[SH_HBC_SH2F]   = "sh2f",
	[SH_HBC_SH2A]   = "sh2a",
	[SH_HBC_SH2AD]  = "sh2ad",
	[SH_HBC_SH3]    = "sh3",
	[SH_HBC_SH4]    = "sh4",
	[SH_HBC_SH4A]   = "sh4a",
};

static int sh_set_reg_model(struct target *target, const char *reg_model)
{
	struct sh_info *sh = target_to_sh(target);

	for (size_t i = 0; i < ARRAY_SIZE(sh_reg_model_list); i++) {
		const char *rm = sh_reg_model_list[i];
		if (strcmp(reg_model, rm) == 0) {
			sh->opt.reg_model = i;

			return 0;
		}
	}

	return ERROR_FAIL;
}

static int sh_set_hbc_model(struct target *target, const char *hbc_model, uint32_t addr)
{
	for (size_t i = 0; i < ARRAY_SIZE(sh_hbc_model_list); i++) {
		const char *hm = sh_hbc_model_list[i];
		if (strcmp(hbc_model, hm) == 0)
			return sh_hbc_configure(target, i, addr);
	}

	return ERROR_FAIL;
}

static int sh_set_hsram_params(struct target *target, uint32_t base, uint32_t size, uint32_t page)
{
	struct sh_info *sh = target_to_sh(target);

	sh->opt.has_hsram = false;

	if (((uint64_t)base + size) > UINT32_MAX)
		goto err_exit;

	if (page == 0)
		goto err_exit;

	if ((page & (page - 1)) != 0)
		goto err_exit;

	if ((base % page) != 0)
		goto err_exit;

	if ((size % page) != 0)
		goto err_exit;

	sh->opt.hsram_base = base;
	sh->opt.hsram_size = size;
	sh->opt.hsram_page = page;

	sh->opt.has_hsram = true;

	return ERROR_OK;

err_exit:
	LOG_TARGET_ERROR(target,
		"Invalid HSRAM parameters: base=0x%08" PRIx32 ", size=%" PRIu32 ", page=%" PRIu32,
		base,
		size,
		page);

	return ERROR_FAIL;
}

static int sh_jim_configure(struct target *target, struct jim_getopt_info *goi)
{
	struct sh_info *sh = target_to_sh(target);

	int e;
	const char *arg;
	const char *val_str;
	int val_str_len;
	jim_wide val_num;

	if(!sh)
		return JIM_CONTINUE;

	arg = Jim_GetString(goi->argv[0], NULL);
	if (!strcmp(arg, "-monitor")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-monitor ?name.bin?");
			return JIM_ERR;
		}

		e = jim_getopt_string(goi, &val_str, &val_str_len);
		if (e != JIM_OK)
			return e;

		sh->opt.monitor = calloc(1, val_str_len + 1);
		if (!sh->opt.monitor)
			return JIM_ERR;

		strncpy(sh->opt.monitor, val_str, val_str_len);

		LOG_TARGET_DEBUG(target, "monitor=%s", sh->opt.monitor);
		return JIM_OK;
	}

	if (!strcmp(arg, "-reg")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-reg ?sh/sh2/sh2a/sh2e...?");

			return JIM_ERR;
		}

		e = jim_getopt_string(goi, &val_str, &val_str_len);
		if (e != JIM_OK)
			return e;

		e = sh_set_reg_model(target, val_str);
		if (e != ERROR_OK)
			return JIM_ERR;

		LOG_TARGET_DEBUG(target, "reg model=%d", sh->opt.reg_model);

		return JIM_OK;
	}

	if (!strcmp(arg, "-rbank")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-rbank ?0/1/2...?");

			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		sh->opt.reg_banks = val_num;

		LOG_TARGET_DEBUG(target, "reg banks=%" PRIu32, sh->opt.reg_banks);

		return JIM_OK;
	}

	if (!strcmp(arg, "-boot")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-boot ?0x0123ABCD?");
			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		sh->opt.ase_boot.u = val_num;

		LOG_TARGET_DEBUG(target, "boot=%08" PRIx32, sh->opt.ase_boot.u);

		return JIM_OK;
	}

	if (!strcmp(arg, "-hsram")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc < 3) {
			Jim_WrongNumArgs(goi->interp,
				goi->argc,
				goi->argv,
				"-hsram ?<base> <size> <page>");
			return JIM_ERR;
		}

		uint32_t ram_args[3] = {0};

		for (uint8_t i = 0; i < 3; i++) {
			e = jim_getopt_wide(goi, &val_num);
			if (e != JIM_OK)
				return e;

			ram_args[i] = val_num;
		}

		e = sh_set_hsram_params(target, ram_args[0], ram_args[1], ram_args[2]);
		if (e != ERROR_OK)
			return JIM_ERR;

		LOG_TARGET_DEBUG(target,
			"Target has HSRAM at 0x%08" PRIx32 ", size=%" PRIu32 ", page_size=%" PRIu32,
			sh->opt.hsram_base,
			sh->opt.hsram_size,
			sh->opt.hsram_page);

		return JIM_OK;
	}

	if (!strcmp(arg, "-noid")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		sh->opt.no_idcode = true;

		LOG_TARGET_DEBUG(target, "No IDCODE present.");

		return JIM_OK;
	}

	if (!strcmp(arg, "-tunnel-ir")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv, "-tunnel-ir ?0x00");
			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		if(val_num < 0 || val_num > UINT32_MAX) {
			LOG_TARGET_ERROR(target, "Invalid tunnel IR.");
			return JIM_ERR;
		}

		e = sh_udi_set_tunnel(&sh->udi, true, val_num);
		if (e != ERROR_OK)
			return e;

		LOG_TARGET_DEBUG(target, "tunnel mode, ir=%" PRIx32, sh->udi.tunnel_ir);

		return JIM_OK;
	}

	if (!strcmp(arg, "-cpu_boot")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv, "-cpu_boot ?0/1/2");
			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		if (val_num > 2 || val_num < 0) {
			LOG_TARGET_ERROR(target, "Invalid cpu_boot, valid values 0/1/2.");
			return JIM_ERR;
		}

		sh->opt.cpu_boot = val_num;

		LOG_TARGET_DEBUG(target, "cpu_boot=%" PRIu32, sh->opt.cpu_boot);

		return JIM_OK;
	}

	if (!strcmp(arg, "-break")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-break ?0x0123ABCD?");
			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		sh->opt.ase_break = val_num;

		LOG_TARGET_DEBUG(target, "break=%08" PRIx32, sh->opt.ase_break);

		return JIM_OK;
	}

	if (!strcmp(arg, "-hbc")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc < 2) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-hbc ?sh2/sh2a/sh2ad/... 0x01ABCDEF?");
			return JIM_ERR;
		}

		e = jim_getopt_string(goi, &val_str, &val_str_len);
		if (e != JIM_OK)
			return e;

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		e = sh_set_hbc_model(target, val_str, val_num);
		if (e != ERROR_OK)
			return JIM_ERR;

		return JIM_OK;
	}

	if (!strcmp(arg, "-hbc_arg")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-hbc_arg ?0x0123ABCD?");
			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		sh->opt.hbc_arg = val_num;

		LOG_TARGET_DEBUG(target, "hbc_arg=%d", sh->opt.hbc_arg);

		return JIM_OK;
	}

	if (!strcmp(arg, "-swbp_instr")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-swbp_instr ?0x0000?");
			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		sh->opt.swbp_instr = val_num;

		LOG_TARGET_DEBUG(target, "swbp_instr=0x%04" PRIx16, sh->opt.swbp_instr);

		return JIM_OK;
	}

	if (!strcmp(arg, "-swbp_offset")) {
		e = jim_getopt_string(goi, &arg, NULL);
		if (e != JIM_OK)
			return e;

		if (goi->argc == 0) {
			Jim_WrongNumArgs(goi->interp, goi->argc, goi->argv,
				"-swbp_offset ?0/2?");
			return JIM_ERR;
		}

		e = jim_getopt_wide(goi, &val_num);
		if (e != JIM_OK)
			return e;

		if (!(val_num == 0 || val_num == 2))
			return JIM_ERR;

		sh->opt.swbp_offset = val_num;

		LOG_TARGET_DEBUG(target, "swbp_offset=%" PRIu32, sh->opt.swbp_offset);

		return JIM_OK;
	}

	return JIM_CONTINUE;
}

static int sh_create_target(struct target *target)
{
	int ret;

	LOG_TARGET_DEBUG(target, "sh_create_target()");

	if (!target->tap)
		return ERROR_FAIL;

	target->arch_info = calloc(1, sizeof(struct sh_info));
	if (!target->arch_info) {
		LOG_TARGET_ERROR(target, "Failed to allocate SH target structure.");
		return ERROR_FAIL;
	}

	struct sh_info *sh = target_to_sh(target);

	sh->timeout_ms = SH_MONITOR_TIMEOUT_MS;

	ret = sh_udi_init(&sh->udi, target->tap, SH_UDI_TIMEOUT_MS);
	if (ret != ERROR_OK)
		return ret;

	return 0;
}

static int sh_init_target(struct command_context *cmd_ctx,
	struct target *target)
{
	LOG_TARGET_DEBUG(target, "sh_init_target()");

	return sh_reg_setup_cache(target);
}

static int sh_get_boot_vectors(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	const uint32_t reg_boot_mode = 0xFFFE1810U;

	switch (sh->opt.cpu_boot) {
		case 0: {
			ret = sh_mem_read32(target, 0, &sh->pc_reset);
			if (ret != ERROR_OK)
				return ret;

			ret = sh_mem_read32(target, 4, &sh->sp_reset);
			if (ret != ERROR_OK)
				return ret;

			break;
		}

		case 1: {
			sh->pc_reset = 0xA0000000;
			sh->sp_reset = 0;

			break;
		}

		case 2: {
			uint32_t boot_mode;

			ret = sh_mem_read32(target, reg_boot_mode, &boot_mode);
			if (ret != ERROR_OK)
				return ret;

			uint32_t vector_base = 0;

			if ((boot_mode & 0x01) != 0)
				vector_base = 0xA0000000;

			ret = sh_mem_read32(target, vector_base, &sh->pc_reset);
			if (ret != ERROR_OK)
				return ret;

			ret= sh_mem_read32(target, (vector_base + 4), &sh->sp_reset);
			if (ret != ERROR_OK)
				return ret;

			break;
		}

		default:
			return ERROR_FAIL;
	}

	return ERROR_OK;
}

static int sh_monitor_boot_pre(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	const uint32_t fam = sh->opt.ase_boot.family;

	LOG_TARGET_DEBUG(target, "Executing pre-load sequence, family=%" PRIu32, fam);

	if (fam > 5)
		return ERROR_FAIL;

	switch (fam) {
		case 0: {	/* Family 0 - 0C - 07 - 06 - */
			ret = sh_udi_break(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			ret = sh_udi_reset_assert(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			ret = sh_udi_reset_negate(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			break;
		}

		case 1: {	/* Family 1 - 01 - 06 - 07 - */
			ret = sh_udi_recover(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			ret = sh_udi_reset_negate(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			ret = sh_udi_reset_assert(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			break;
		}

		case 2:
		case 3:
		case 4: {	/* Family 2 / 3 / 4 */
			ret = sh_udi_reset_negate(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			ret = sh_udi_reset_assert(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			break;
		}

		case 5:	/* SH7786 only, not for now. */
		default:
			break;
	}

	return 0;
}

static uint32_t sh_monitor_boot_sect_pack(struct target *target, uint32_t addr,
	uint32_t size)
{
	struct sh_info *sh = target_to_sh(target);
	const uint32_t packer = sh->opt.ase_boot.packer;

	switch (packer) {
		case 0:
			return addr + size;
		case 1:
			return (addr << 16) | ((addr + size - 4) & 0xFFFF);
		case 2:
			return ((addr + size - 2) << 16) | (addr & 0xFFFF);
		case 3:
		default:
			return ((addr + size - 4) << 16) | (addr & 0xFFFF);
	}
}

static int sh_monitor_boot_load_sect(struct target *target, uint32_t addr,
	const uint8_t *data, uint32_t size)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	ret = sh_udi_ase_load_start(&sh->udi);
	if (ret != ERROR_OK)
		return ret;

	uint32_t ctrl = sh_monitor_boot_sect_pack(target, addr, size);

	ret = sh_udi_exchange_data_nowait(&sh->udi, ctrl, NULL);
	if (ret != ERROR_OK)
		return ret;

	for (uint32_t i = 0; i < size; i += 4) {
		const uint32_t v = be_to_h_u32(&data[i]);

		ret = sh_udi_exchange_data(&sh->udi, v, NULL);
		if (ret != ERROR_OK)
			return ret;
	}

	LOG_TARGET_DEBUG(target, "loaded size=%" PRIu32 ", ctrl=0x%08" PRIx32, size, ctrl);

	return 0;
}

static int sh_monitor_boot_load(struct target *target)
{
	int ret = 0;
	struct sh_info *sh = target_to_sh(target);
	FILE *fp;

	fp = fopen(sh->opt.monitor, "rb");
	if (!fp) {
		ret = errno;
		LOG_TARGET_ERROR(target, "unable to open monitor binary, %s", strerror(ret));

		return ERROR_FAIL;
	}

	fseek(fp, 0, SEEK_END);
	long monitor_size = ftell(fp);
	fseek(fp, 0, SEEK_SET);

	LOG_TARGET_DEBUG(target, "monitor size=%ld", monitor_size);

	struct sh_mon_section_info {
		uint32_t addr;
		uint32_t size;
		uint32_t offs;
	};

	int section_count = 0;
	struct sh_mon_section_info *section_list = NULL;

	/* First pass: build the section list */
	for (;;) {
		uint8_t hdr[8];
		if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
			ret = ERROR_FAIL;
			break;
		}

		const uint32_t sect_addr = be_to_h_u32(hdr);
		const uint32_t sect_size = be_to_h_u32(&hdr[4]);

		LOG_TARGET_DEBUG(target,
			"section %d addr=%08" PRIx32 ", size=%" PRIu32,
			section_count,
			sect_addr,
			sect_size);

		/* Sanity check for invalid header */
		if (sect_size > monitor_size - 8) {
			ret = ERROR_FAIL;
			break;
		}

		struct sh_mon_section_info *nsi = realloc(section_list,
				(section_count + 1) * sizeof(struct sh_mon_section_info));
		if (!nsi) {
			ret = ERROR_FAIL;
			break;
		}

		nsi[section_count].addr = sect_addr;
		nsi[section_count].size = sect_size;
		nsi[section_count].offs = ftell(fp);

		section_list = nsi;
		section_count++;

		/* Step through next section header. */
		fseek(fp, sect_size, SEEK_CUR);

		if (ftell(fp) >= monitor_size)
			break;	/* No more sections */
	}

	if (ret != ERROR_OK)
		goto free_list_exit;

	size_t buf_size = 0;
	uint8_t *buf = NULL;

	/* Second pass: Merge sections. */
	for (int i = 0; i < section_count; i++) {
		struct sh_mon_section_info *si = &section_list[i];

		if (i > 0) {
			/* Check if the sections are contiguous, if not, pad the data to next
			 * section */
			struct sh_mon_section_info *psi = &section_list[i - 1];

			const uint32_t psi_end = psi->addr + psi->size;
			const uint32_t pad_size = si->addr - psi_end;

			/* Sanity check 1: section overlap */
			if (si->addr < psi_end) {
				LOG_TARGET_ERROR(target,
					"Malformed monitor image: section overlapped at %" PRIx32
					".",
					si->addr);

				ret = ERROR_FAIL;
				break;
			}

			if (si->addr > psi_end) {
				/* Section need padding. */

				/* Likely invalid pad size, the ASE memory is not that large. */
				if (pad_size > 32 * 1024) {
					ret = ERROR_FAIL;
					break;
				}

				uint8_t *new_buf = realloc(buf, buf_size + pad_size);
				if (!new_buf) {
					ret = ERROR_FAIL;
					break;
				}

				buf = new_buf;

				memset(&buf[buf_size], 0xFF, pad_size);

				buf_size += pad_size;
			}
		}

		if (((uint64_t)si->addr + si->size) > UINT32_MAX) {
			LOG_TARGET_ERROR(target, "Malformed monitor image: overflowed.");
			ret = ERROR_FAIL;
			break;
		}

		uint8_t *new_buf = realloc(buf, buf_size + si->size);
		if (!new_buf) {
			ret = ERROR_FAIL;
			break;
		}

		buf = new_buf;

		fseek(fp, si->offs, SEEK_SET);
		if (fread(&buf[buf_size], 1, si->size, fp) != si->size) {
			ret = ERROR_FAIL;
			break;
		}

		buf_size += si->size;
	}

	if (ret != ERROR_OK)
		goto free_buf_exit;

	ret = sh_monitor_boot_load_sect(target, section_list[0].addr, buf, buf_size);

free_buf_exit:
	free(buf);

free_list_exit:
	free(section_list);

	fclose(fp);
	return ret;
}

static int sh_monitor_boot_post(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	const uint32_t loader = sh->opt.ase_boot.loader;

	if (loader > 4)
		return ERROR_FAIL;

	ret = sh_udi_ase_load_end(&sh->udi);
	if (ret != ERROR_OK)
		return ret;

	if (loader == 1 || loader == 3) {
		ret = sh_udi_reset_negate(&sh->udi);
		if (ret != ERROR_OK)
			return ret;
	}

	return 0;
}

static int sh_monitor_boot(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	ret = sh_monitor_boot_pre(target);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_monitor_boot_load(target);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_monitor_boot_post(target);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mon_break_check(target, NULL, sh->timeout_ms);
	if (ret != ERROR_OK)
		return ret;

	/* After initial monitor boot, we are now in monitor's command handler. */

	if (target->state == TARGET_UNKNOWN)
		target->debug_reason = DBG_REASON_DBGRQ;

	target->state = TARGET_HALTED;

	uint32_t version;
	ret = sh_mon_get_version(target, &version);
	if (ret != ERROR_OK)
		return ret;

	LOG_TARGET_INFO(target, "Monitor version: 0x%08" PRIx32, version);

	ret = sh_hbc_init(target);
	if (ret != ERROR_OK)
		return ret;

	ret= sh_get_boot_vectors(target);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_reg_set_pc(target, sh->pc_reset);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_reg_set_sp(target, sh->sp_reset);
	if (ret != ERROR_OK)
		return ret;

	/* Cache SR on each break, this will be used to determine the register bank */
	return sh_reg_get_sr(target, &sh->sr_break);
}

static int sh_examine(struct target *target)
{
	LOG_TARGET_DEBUG(target, "Starting examine");
	if (target_was_examined(target)) {
		LOG_TARGET_DEBUG(target, "Target was already examined.");
		return ERROR_OK;
	}

	struct sh_info *sh = target_to_sh(target);

	uint32_t idcode;
	int ret;

	LOG_TARGET_DEBUG(target,
		"fam=%" PRIu32 ",ldr=%" PRIu32 ",apk=%" PRIu32,
		sh->opt.ase_boot.family,
		sh->opt.ase_boot.loader,
		sh->opt.ase_boot.packer);

	if (sh->opt.no_idcode) {
		ret = sh_udi_bypass(&sh->udi);
		if (ret != ERROR_OK)
			return ret;

	} else {
		ret = sh_udi_idcode(&sh->udi, &idcode);
		if (ret != ERROR_OK)
			return ret;

		LOG_TARGET_DEBUG(target, "udi idcode=0x%08" PRIx32, idcode);
	}

	return sh_monitor_boot(target);
}

static int sh_assert_reset(struct target *target)
{
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "Assert reset");

	target->state = TARGET_RESET;

	register_cache_invalidate(sh->reg_cache);

	return ERROR_OK;
}

static int sh_negate_reset(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	struct breakpoint *breakpoint = target->breakpoints;

	enum target_event next_event = TARGET_EVENT_HALTED;

	LOG_TARGET_DEBUG(target, "Negate reset");

	ret = sh_monitor_boot(target);
	if (ret != ERROR_OK)
		return ret;

	target->debug_reason = DBG_REASON_DBGRQ;

	/* mark all hardware breakpoints as unset */
	while (breakpoint) {
		if (breakpoint->type == BKPT_HARD)
			breakpoint->is_set = false;
		breakpoint = breakpoint->next;
	}

	if (!target->reset_halt) {
		ret = sh_mon_go(target);
		if (ret != ERROR_OK)
			return ret;

		target->state = TARGET_RUNNING;
		target->debug_reason = DBG_REASON_NOTHALTED;
		next_event = TARGET_EVENT_RESUMED;

		register_cache_invalidate(sh->reg_cache);
	}

	return target_call_event_callbacks(target, next_event);
}

static int sh_halt_break_sequence(struct target *target)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);
	uint32_t ase_break = sh->opt.ase_break;

	switch (ase_break) {
		case 0: {
			return sh_udi_break(&sh->udi);
		}

		case 1: {
			ret = sh_udi_recover(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			return sh_udi_break(&sh->udi);
		}

		case 4: {
			ret = sh_udi_break(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			return sh_udi_reset_negate(&sh->udi);
		}

		case 2:
		case 3:
		case 5:
		default: {
			ret = sh_udi_reset_negate(&sh->udi);
			if (ret != ERROR_OK)
				return ret;

			return sh_udi_break(&sh->udi);
		}
	}

	return 0;
}

static int sh_halt(struct target *target)
{
	int ret;

	LOG_TARGET_DEBUG(target, "halt requested");

	if (target->state == TARGET_HALTED)
		return 0;

	ret = sh_halt_break_sequence(target);
	if (ret != ERROR_OK)
		return ret;

	return sh_break_check(target, SH_MONITOR_TIMEOUT_MS);
}

static int sh_resume(struct target *target,
	bool current,
	target_addr_t address,
	bool handle_breakpoints,
	bool debug_execution)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	enum target_state next_state;
	enum target_event next_event;

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	if (!current) {
		if (address > UINT32_MAX)
			return ERROR_COMMAND_ARGUMENT_OVERFLOW;

		ret = sh_reg_set_pc(target, (uint32_t)address);
		if (ret != ERROR_OK)
			return ret;
	}

	if (handle_breakpoints) {
		/* TODO: Handle breakpoints */
	}

	if (debug_execution) {
		/* TODO: Handle flash algorithms (not now) */
		next_state = TARGET_DEBUG_RUNNING;
		next_event= TARGET_EVENT_DEBUG_RESUMED;
	} else {
		next_state = TARGET_RUNNING;
		next_event = TARGET_EVENT_RESUMED;
	}

	ret = sh_mon_go(target);
	if (ret != ERROR_OK)
		return ret;

	register_cache_invalidate(sh->reg_cache);

	target->state = next_state;
	target->debug_reason = DBG_REASON_NOTHALTED;

	return target_call_event_callbacks(target, next_event);
}

static int sh_step(struct target *target,
	bool current,
	target_addr_t address,
	bool handle_breakpoints)
{
	int ret;
	enum sh_mon_break_reason reason;
	struct sh_info *sh = target_to_sh(target);

	if (target->state != TARGET_HALTED)
		return ERROR_TARGET_NOT_HALTED;

	if (!current) {
		if (address > UINT32_MAX)
			return ERROR_COMMAND_ARGUMENT_OVERFLOW;

		ret = sh_reg_set_pc(target, (uint32_t)address);
		if (ret != ERROR_OK)
			return ret;
	}

	/*
	 * TODO:
	 * If step PC overlaps with existing breakpoint,
	 * we need to temporarily disable that breakpoint.
	 */

	ret = sh_hbc_step(target);
	if (ret != ERROR_OK)
		return ret;

	ret = sh_mon_go(target);
	if (ret != ERROR_OK)
		goto clear_step_exit;

	register_cache_invalidate(sh->reg_cache);

	target->state = TARGET_RUNNING;
	target->debug_reason = DBG_REASON_SINGLESTEP;

	target_call_event_callbacks(target, TARGET_EVENT_RESUMED);

	LOG_TARGET_DEBUG(target, "start step, pc=0x%08" PRIx32, (uint32_t)address);

	/*
	 * Note: OpenOCD requires step() function handles entire state,
	 * not leaving to poll() for a break check.
	 */

	ret = sh_mon_break_check(target, &reason, SH_MONITOR_TIMEOUT_MS);
	if (ret != ERROR_OK)
		return ret;

	target->state = TARGET_HALTED;

	/* Cache SR on each break, this will be used to determine the register bank */
	ret = sh_reg_get_sr(target, &sh->sr_break);
	if (ret != ERROR_OK)
		goto clear_step_exit;

	/* Possible step onto an armed hardware breakpoint, so both fired. Accept both. */
	if (!((reason == SH_MON_BREAK_STEP) || (reason == SH_MON_BREAK_HARD))) {
		ret = ERROR_FAIL;

		goto clear_step_exit;
	}

	ret = sh_hbc_post_step(target);
	if (ret != ERROR_OK)
		return ret;

	return target_call_event_callbacks(target, TARGET_EVENT_HALTED);

clear_step_exit:
	sh_hbc_post_step(target);

	return ret;
}

static int sh_arch_state(struct target *target)
{
	int ret;

	uint32_t pc;
	if (target->state != TARGET_HALTED)
		return 0;

	ret = sh_reg_get_pc(target, &pc);
	if (ret != ERROR_OK)
		return ret;

	LOG_USER("target halted: %s, pc: 0x%08" PRIx32, debug_reason_name(target), pc);

	return 0;
}

static int sh_write_memory(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count,
	const uint8_t *buffer)
{
	return sh_mem_write(target, address, size, count, buffer);
}

static int sh_read_memory(struct target *target,
	target_addr_t address,
	uint32_t size,
	uint32_t count,
	uint8_t *buffer)
{
	return sh_mem_read(target, address, size, count, buffer);
}

static int sh_add_sw_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "add sw breakpoint to 0x%"TARGET_PRIxADDR, breakpoint->address);

	if ((breakpoint->address % 2) != 0)
		return ERROR_TARGET_UNALIGNED_ACCESS;

	if (breakpoint->length != 2)
		return ERROR_FAIL;

	ret = sh_mem_read(target, breakpoint->address, 2, 1, breakpoint->orig_instr);
	if (ret != ERROR_OK)
		return ret;

	uint8_t buf_brk[2];

	target_buffer_set_u16(target, buf_brk, sh->opt.swbp_instr);

	/* Patch original instructions */
	ret = sh_mem_write(target, breakpoint->address, 2, 1, buf_brk);
	if (ret != ERROR_OK)
		return ret;

	breakpoint->is_set = true;

	return 0;
}

static int sh_remove_sw_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	int ret;
	struct sh_info *sh = target_to_sh(target);

	LOG_TARGET_DEBUG(target, "remove sw breakpoint at 0x%"TARGET_PRIxADDR, breakpoint->address);

	uint8_t buf_brk[2];

	ret = sh_mem_read(target, breakpoint->address, 2, 1, buf_brk);
	if (ret != ERROR_OK)
		return ret;

	const uint16_t instr_read = target_buffer_get_u16(target, buf_brk);

	if (instr_read != sh->opt.swbp_instr) {
		LOG_TARGET_WARNING(target, "swbp address overwritten, code changed itself?");

		goto skip_restore;
	}

	ret = sh_mem_write(target, breakpoint->address, 2, 1, breakpoint->orig_instr);
	if (ret != ERROR_OK)
		return ret;

skip_restore:
	breakpoint->is_set = false;

	return 0;
}

static int sh_add_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	if (breakpoint->is_set) {
		LOG_TARGET_WARNING(target, "breakpoint is already set.");
		return ERROR_OK;
	}

	switch (breakpoint->type) {
		case BKPT_HARD:
			return sh_hbc_add_breakpoint(target, breakpoint);

		case BKPT_SOFT:
			return sh_add_sw_breakpoint(target, breakpoint);

		default:
			return ERROR_FAIL;
	}
}

static int sh_remove_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	if (!breakpoint->is_set) {
		LOG_TARGET_WARNING(target, "breakpoint is not set.");
		return ERROR_OK;
	}

	switch (breakpoint->type) {
		case BKPT_HARD:
			return sh_hbc_remove_breakpoint(target, breakpoint);

		case BKPT_SOFT:
			return sh_remove_sw_breakpoint(target, breakpoint);

		default:
			return ERROR_FAIL;
	}
}

static int sh_add_watchpoint(struct target *target, struct watchpoint *watchpoint)
{
	return 0;
}

static int sh_remove_watchpoint(struct target *target, struct watchpoint *watchpoint)
{
	return 0;
}

static const char *sh_get_gdb_arch(const struct target *target)
{
	struct sh_info *sh = target_to_sh(target);

	return sh_reg_model_list[sh->opt.reg_model];
}

static int sh_get_gdb_reg_list(struct target *target,
	struct reg ***reg_list,
	int *reg_list_size,
	enum target_register_class reg_class)
{
	switch (reg_class) {
		case REG_CLASS_GENERAL:
			return sh_reg_build_gdb_list_general(target, reg_list, reg_list_size);

		case REG_CLASS_ALL:
			return sh_reg_build_gdb_list_all(target, reg_list, reg_list_size);
	}

	return 0;
}

struct target_type sh_target = {
	.name = "sh",

	.target_create = sh_create_target,
	.target_jim_configure = sh_jim_configure,
	.init_target = sh_init_target,

	.examine = sh_examine,

	.poll = sh_poll,
	.assert_reset = sh_assert_reset,
	.deassert_reset = sh_negate_reset,

	.halt = sh_halt,
	.resume = sh_resume,
	.step = sh_step,
	.arch_state = sh_arch_state,

	.write_memory = sh_write_memory,
	.read_memory = sh_read_memory,

	.add_breakpoint = sh_add_breakpoint,
	.add_watchpoint = sh_add_watchpoint,
	.remove_breakpoint = sh_remove_breakpoint,
	.remove_watchpoint = sh_remove_watchpoint,

	.get_gdb_arch = sh_get_gdb_arch,
	.get_gdb_reg_list = sh_get_gdb_reg_list,
};
