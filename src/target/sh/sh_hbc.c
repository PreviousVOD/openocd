/* SPDX-License-Identifier: GPL-2.0-or-later */

#include <helper/log.h>
#include <helper/time_support.h>
#include <target/target.h>
#include <target/target_type.h>

#include "sh.h"
#include "sh_hbc.h"

int sh_hbc_add_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	return 0;
}

int sh_hbc_add_watchpoint(struct target *target, struct watchpoint *watchpoint)
{
	return 0;
}

int sh_hbc_remove_breakpoint(struct target *target, struct breakpoint *breakpoint)
{
	return 0;
}

int sh_hbc_remove_watchpoint(struct target *target, struct breakpoint *breakpoint)
{
	return 0;
}