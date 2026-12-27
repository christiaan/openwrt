# SPDX-License-Identifier: GPL-2.0-only
#
# The LZMA kernel loader of the lantiq target, cut down to what a board
# needs whose boot loader starts a piece of code and not a kernel image.
# See Build/drayos-image in ../draytek.mk for the one board that does.

include $(TOPDIR)/rules.mk

LZMA_TEXT_START	:=
IMAGE_BASE	:=
IMAGE_OFFS	:=
LOADER		:= loader.bin
LOADER_NAME	:= $(basename $(notdir $(LOADER)))
TARGET_DIR	:=
PLATFORM	:= xrx500

ifeq ($(TARGET_DIR),)
TARGET_DIR	:= $(KDIR)
endif

LOADER_BIN	:= $(TARGET_DIR)/$(LOADER_NAME).bin

PKG_NAME := lzma-loader
PKG_BUILD_DIR := $(KDIR)/$(PKG_NAME)

.PHONY : loader-compile loader.bin

$(PKG_BUILD_DIR)/.prepared:
	mkdir $(PKG_BUILD_DIR)
	$(CP) ./src/* $(PKG_BUILD_DIR)/
	touch $@

loader-compile: $(PKG_BUILD_DIR)/.prepared
	$(MAKE) -C $(PKG_BUILD_DIR) CROSS_COMPILE="$(TARGET_CROSS)" \
		LZMA_TEXT_START=$(LZMA_TEXT_START) \
		IMAGE_BASE=$(IMAGE_BASE) \
		IMAGE_OFFS=$(IMAGE_OFFS) \
		PLATFORM="$(PLATFORM)" \
		clean all

loader.bin: $(PKG_BUILD_DIR)/loader.bin
	$(CP) $< $(LOADER_BIN)

download:
prepare: $(PKG_BUILD_DIR)/.prepared
compile: loader-compile

install:

clean:
	rm -rf $(PKG_BUILD_DIR)
