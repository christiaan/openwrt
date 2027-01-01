# SPDX-License-Identifier: GPL-2.0-only
#
# Image rules for DrayTek boards. The text below is about the Vigor166, a
# GRX350 board that boots from a 16 MiB SPI NOR flash.
#
# Its boot loader is a U-Boot derivative, but it does not run bootcmd and it
# does not start a uImage by itself. It wants the vendor's format at 0x100000
# of the flash:
#
#   +0x000  the length of the image, at most 0xf00000
#   +0x004  a header that it does not read for starting
#   +0x100  code: it copies 512 KiB from here to an address of its own and
#           jumps there, 0x80024000 on the Vigor166
#   end     the complement of the sum of all words before
#
# and it reads the whole image to 0x86000000 before it does that. So the
# code at 0x100 is a small loader, and the kernel is a uImage at
# DRAYOS_KERNEL_OFFS behind the start, where the loader unpacks it from
# and where the kernel's partition parser finds its header (openwrt,offset
# in the device tree is the same number). drayos-image.py puts the three
# together.
#
# The boot loader's own way of writing an image takes the same file: with
# the reset key held while the power comes on it waits as a TFTP server at
# 192.168.1.1 for a file whose name starts with "v166" and ends in ".bin",
# checks the length and the sum and writes it to 0x100000.

# Where the boot loader puts the code is a matter of the board, so each
# device names it: DRAYOS_LOADER_ADDR in its definition.
# DRAYOS_MODEL is the name of the board in drayos-image.py.
DEVICE_VARS += DRAYOS_LOADER_ADDR DRAYOS_MODEL
DRAYOS_IMAGE_BASE := 0x86000000
DRAYOS_KERNEL_OFFS := 0x10000

define Build/drayos-image
	rm -rf $@.src
	$(MAKE) -C lzma-loader \
		PKG_BUILD_DIR="$@.src" \
		TARGET_DIR="$(dir $@)" LOADER_NAME="$(notdir $@).loader" \
		LZMA_TEXT_START=$(DRAYOS_LOADER_ADDR) \
		IMAGE_BASE=$(DRAYOS_IMAGE_BASE) \
		IMAGE_OFFS=$(DRAYOS_KERNEL_OFFS) \
		compile loader.bin
	$(TOPDIR)/target/linux/intel-mips/image/drayos-image.py \
		$@.loader.bin $@ $@.new $(DRAYOS_KERNEL_OFFS) $(DRAYOS_MODEL)
	mv $@.new $@
	rm -rf $@.src $@.loader.bin
endef

define Device/draytek_vigor166
  DEVICE_VENDOR := DrayTek
  DEVICE_MODEL := Vigor166
  SOC := xrx500
  # Kept n like the other boards of this target: it is not upstream.
  DEFAULT := n
  # CONFIG_VIGOR166_RAM_TOP_8M: the same board with a device tree that
  # leaves out less of the memory, see image/Config.in.
  DEVICE_DTS := draytek_vigor166$(if $(CONFIG_VIGOR166_RAM_TOP_8M),-ram-top-8m)
  DRAYOS_LOADER_ADDR := 0x80024000
  DRAYOS_MODEL := v166
  # The loader unpacks either kernel, so the one with the root file system
  # inside is compressed as well. It is the image for the first
  # installation: the boot loader writes it, it runs from RAM, and
  # sysupgrade then writes the real one.
  KERNEL := kernel-bin | append-dtb | lzma | uImage lzma | drayos-image
  KERNEL_INITRAMFS := kernel-bin | append-dtb | lzma | uImage lzma | \
	drayos-image
  # The firmware partition is the 15 MiB behind the boot loader, its
  # environment and the vendor's configuration blocks.
  BLOCKSIZE := 64k
  IMAGE_SIZE := 15360k
  IMAGES := sysupgrade.bin
  IMAGE/sysupgrade.bin := append-kernel | pad-to $$$$(BLOCKSIZE) | \
	append-rootfs | pad-rootfs | check-size | append-metadata
  # The four lamps of the panel hang off GPIOs of the SoC. The DSL chip is
  # a VRX618 on PCIe: kernel drivers and the daemon that runs the line.
  # The temperature sensor of the SoC is enabled in the device tree.
  DEVICE_PACKAGES := kmod-dsa-lantiq-gswip-xrx500 xrx500-phy11g-firmware \
	pciutils kmod-leds-gpio kmod-vrx619-dsl vrx618-dsl-control \
	kmod-hwmon-xrx500-temp
endef
TARGET_DEVICES += draytek_vigor166

# The Vigor2765 starts the same format from its NAND, at another address. Its
# boot loader also wants a signature in the header, see drayos-image.py.
define Device/draytek_vigor2765ac
  DEVICE_VENDOR := DrayTek
  DEVICE_MODEL := Vigor2765ac
  SOC := xrx500
  DEFAULT := n
  DEVICE_DTS := draytek_vigor2765ac
  DRAYOS_LOADER_ADDR := 0x80022000
  DRAYOS_MODEL := v2765
  KERNEL := kernel-bin | append-dtb | lzma | uImage lzma | \
	drayos-image
  KERNEL_INITRAMFS := $$(KERNEL)
  KERNEL_SIZE := 8192k
  BLOCKSIZE := 128k
  PAGESIZE := 2048
  IMAGES := sysupgrade.bin
  IMAGE/sysupgrade.bin := sysupgrade-tar | append-metadata
  DEVICE_PACKAGES := kmod-dsa-lantiq-gswip-xrx500 xrx500-phy11g-firmware \
	kmod-leds-lgm-sso kmod-leds-gpio kmod-mt7615e kmod-mt7615-firmware \
	wpad-basic-mbedtls nand-utils kmod-hwmon-xrx500-temp kmod-xrx500-pae
endef
TARGET_DEVICES += draytek_vigor2765ac
