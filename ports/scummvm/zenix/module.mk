# SPDX-License-Identifier: GPL-2.0-only
MODULE := backends/platform/zenix

MODULE_OBJS := \
	zenix.o

# We don't use rules.mk but rather manually update OBJS and MODULE_DIRS.
MODULE_OBJS := $(addprefix $(MODULE)/, $(MODULE_OBJS))
OBJS := $(MODULE_OBJS) $(OBJS)
MODULE_DIRS += $(sort $(dir $(MODULE_OBJS)))

# the sound's inner loops, for speed; all else for size
audio/softsynth/opl/mame.o audio/rate.o audio/mixer.o: override CXXFLAGS += -O2
