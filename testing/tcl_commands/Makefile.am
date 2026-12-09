# SPDX-License-Identifier: GPL-2.0-or-later

DUMMY_TESTS = \
	test-target-create-command.cfg \
	test-target-configure-cget-command.cfg \
	test-target-smp-command.cfg

TESTS =
if DUMMY
TESTS += $(DUMMY_TESTS)
endif
if AL_LINK
TESTS += test-al-link-config.cfg
endif

EXTRA_DIST = utils.tcl $(DUMMY_TESTS) test-al-link-config.cfg

TEST_EXTENSIONS = .cfg
CFG_LOG_COMPILER = $(top_builddir)/src/openocd
AM_CFG_LOG_FLAGS = -s $(abs_top_srcdir)/tcl -f $(abs_srcdir)/utils.tcl -f
