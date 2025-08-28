#  SPDX-License-Identifier: BSD-3-Clause
#  Copyright (C) 2015 Intel Corporation.
#  All rights reserved.
#

SPDK_ROOT_DIR := $(abspath $(CURDIR)/..)
include $(SPDK_ROOT_DIR)/mk/spdk.common.mk

# Avoid examples which we don't support or not verified
# DIRS-y += accel bdev blob ioat nvme sock vmd nvmf util
DIRS-y += nvme

DIRS-$(CONFIG_IDXD) += idxd

ifeq ($(OS),Linux)
# Interrupt_tgt is a new concept come from spdk v20.10, needed R&D
# DIRS-$(CONFIG_VHOST) += interrupt_tgt
endif

.PHONY: all clean $(DIRS-y)

all: $(DIRS-y)
clean: $(DIRS-y)

include $(SPDK_ROOT_DIR)/mk/spdk.subdirs.mk
