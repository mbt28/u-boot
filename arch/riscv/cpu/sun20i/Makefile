# SPDX-License-Identifier: GPL-2.0+

obj-y += cache.o
obj-y += cpu.o
ifeq ($(CONFIG_XPL_BUILD),y)
obj-$(CONFIG_SPL_SUN20I_FEL_REQUEST) += fel_request.o
obj-y += fel_utils.o
obj-y += spl.o
endif
ifndef CONFIG_$(PHASE_)TIMER
obj-y += timer.o
endif
