#
# Makefile for the LZMA compressed kernel loader for
# Intel xRX500 based boards, taken from the one for
# Atheros AR7XXX/AR9XXX based boards
#
# Copyright (C) 2011 Gabor Juhos <juhosg@openwrt.org>
#
# Some parts of this file was based on the OpenWrt specific lzma-loader
# for the BCM47xx and ADM5120 based boards:
#	Copyright (C) 2004 Manuel Novoa III (mjn3@codepoet.org)
#	Copyright (C) 2005 Mineharu Takahara <mtakahar@yahoo.com>
#	Copyright (C) 2005 by Oleg I. Vdovikin <oleg@cs.msu.su>
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License version 2 as published
# by the Free Software Foundation.
#

LZMA_TEXT_START	:=
IMAGE_BASE	:=
IMAGE_OFFS	:=
PLATFORM	:=
CACHE_FLAGS	:=

CC		:= $(CROSS_COMPILE)gcc
OBJCOPY		:= $(CROSS_COMPILE)objcopy
include $(PLATFORM).mk

BIN_FLAGS	:= -O binary -R .reginfo -R .note -R .comment -R .mdebug \
		   -R .MIPS.abiflags -S

CFLAGS		= -D__KERNEL__ -Wall -Wstrict-prototypes -Wno-trigraphs -Os \
		  -fno-strict-aliasing -fno-common -fomit-frame-pointer -G 0 \
		  -mno-abicalls -fno-pic -ffunction-sections -pipe -mlong-calls \
		  -fno-common -ffreestanding -fhonour-copts -nostartfiles \
		  -mabi=32 -march=mips32r2 \
		  -Wa,-32 -Wa,-march=mips32r2 -Wa,-mips32r2 -Wa,--trap
CFLAGS		+= -D_LZMA_PROB32
CFLAGS		+= -DARCH=$(PLATFORM)
CFLAGS		+= -DCONFIG_IMAGE_BASE=$(IMAGE_BASE) -DCONFIG_IMAGE_OFFS=$(IMAGE_OFFS)
CFLAGS		+= $(CACHE_FLAGS)
CFLAGS		+= -flto

ASFLAGS		= $(CFLAGS) -D__ASSEMBLY__

LDFLAGS		= -static -Wl,--gc-sections -Wl,-no-warn-mismatch
LDFLAGS		+= -Wl,-e,startup -T loader.lds -Wl,-Ttext,$(LZMA_TEXT_START)
LDFLAGS		+= -flto -fwhole-program

OBJECTS		:= head.o loader.o cache.o board-$(PLATFORM).o printf.o LzmaDecode.o

all: loader.bin

%.o : %.c
	$(CC) $(CFLAGS) -c -o $@ $<

%.o : %.S
	$(CC) $(ASFLAGS) -c -o $@ $<

loader: $(OBJECTS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJECTS)

loader.bin: loader
	$(OBJCOPY) $(BIN_FLAGS) $< $@

clean:
	rm -f loader *.bin *.o
