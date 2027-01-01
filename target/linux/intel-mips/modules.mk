# SPDX-License-Identifier: GPL-2.0-only
#
# Target level, which is also the only level that would work: package/kernel/
# linux/Makefile builds its list by globbing target/linux/* exactly one level
# deep, so a modules.mk under a subtarget directory would never be read at all.
# DEPENDS keeps these packages off other targets; which board carries which is
# decided per device in image/seale.mk.

define KernelPackage/leds-lgm-sso
  SUBMENU:=$(LEDS_MENU)
  TITLE:=Intel SSO LED controller support
  KCONFIG:=CONFIG_LEDS_LGM
  FILES:=$(LINUX_DIR)/drivers/leds/blink/leds-lgm-sso.ko
  DEPENDS:=@TARGET_intel_mips
  #
  # The trailing 1 is the boot flag: it puts the module in
  # /etc/modules-boot.d rather than /etc/modules.d, so preinit loads it
  # instead of the normal modules stage. That matters here because the
  # boot-progress and failsafe states are set during preinit, and a missing
  # LED is silent -- led_set_attr() in lib/functions/leds.sh tests for the
  # sysfs file and skips the write when it is absent, so a late module means
  # a dark panel and no diagnostic. The DT carries default-state = "on" for
  # the power lamp to cover the window before even this load happens.
  #
  AUTOLOAD:=$(call AutoLoad,60,leds-lgm-sso,1)
endef

define KernelPackage/leds-lgm-sso/description
  Kernel support for the Serial Shift Output LED controller in the GSWIP
  block of Intel MIPS SoCs. Drives the FRITZ!Box 7590's front panel, whose
  lamps hang off a shift register rather than off SoC GPIOs.
endef

$(eval $(call KernelPackage,leds-lgm-sso))

define KernelPackage/dsa-lantiq-gswip-xrx500
  SUBMENU:=$(NETWORK_DEVICES_MENU)
  TITLE:=Lantiq/Intel GSWIP 3.0 switch support
  KCONFIG:=CONFIG_NET_DSA_LANTIQ_GSWIP_XRX500
  FILES:= \
	$(LINUX_DIR)/drivers/net/dsa/lantiq/lantiq_gswip_common.ko \
	$(LINUX_DIR)/drivers/net/dsa/lantiq/lantiq_gswip_xrx500.ko
  DEPENDS:=@TARGET_intel_mips +xrx500-phy11g-firmware
  #
  # The trailing 1 is the boot flag: /etc/modules-boot.d rather than
  # /etc/modules.d, so preinit loads it. The integrated PHYs stay in ROM
  # mode until their firmware is read out of the root filesystem, so the
  # driver cannot be built in -- and it has to run before the network
  # comes up, because until the switch registers there are no ports at
  # all and failsafe has no LAN jack.
  #
  # The two modules are named in link order. The second depends on the
  # first, which is a library rather than a driver of its own.
  #
  AUTOLOAD:=$(call AutoLoad,41,lantiq_gswip_common lantiq_gswip_xrx500,1)
endef

define KernelPackage/dsa-lantiq-gswip-xrx500/description
  Distributed Switch Architecture driver for the two GSWIP 3.0 switch
  macros of the Intel xRX500 SoC family, the four-port LAN macro every
  board has and the WAN macro of the GRX550 die. It brings up the
  integrated Gigabit PHYs from firmware in the root filesystem, so
  without this package no front-panel port comes up.
endef

$(eval $(call KernelPackage,dsa-lantiq-gswip-xrx500))


define KernelPackage/hwmon-xrx500-temp
  SUBMENU:=$(HWMON_MENU)
  TITLE:=Temperature sensor of the Intel xRX500 SoCs
  KCONFIG:=CONFIG_SENSORS_XRX500_TEMP
  FILES:=$(LINUX_DIR)/drivers/hwmon/xrx500-temp.ko
  DEPENDS:=@TARGET_intel_mips +kmod-hwmon-core +kmod-thermal
  AUTOLOAD:=$(call AutoProbe,xrx500-temp)
endef

define KernelPackage/hwmon-xrx500-temp/description
  Kernel support for the temperature sensor on the die of the GRX350 and
  GRX550, as a hwmon device with two inputs. It binds only where the device
  tree of the board enables the sensor. There the kernel also watches both
  inputs as thermal zones and powers the system off at 125 degrees.
endef

$(eval $(call KernelPackage,hwmon-xrx500-temp))


define KernelPackage/crypto-hw-eip97-xrx500
  SUBMENU:=$(CRYPTO_MENU)
  TITLE:=EIP-97 cryptographic engine of the Intel xRX500 SoCs
  KCONFIG:= \
	CONFIG_CRYPTO_HW=y \
	CONFIG_CRYPTO_DEV_EIP97_XRX500
  FILES:=$(LINUX_DIR)/drivers/crypto/eip97-xrx500/eip97-xrx500.ko
  DEPENDS:=@TARGET_intel_mips +kmod-crypto-aead +kmod-crypto-hash \
	+kmod-crypto-sha256 +kmod-crypto-sha512
  AUTOLOAD:=$(call AutoProbe,eip97-xrx500)
endef

define KernelPackage/crypto-hw-eip97-xrx500/description
  Kernel support for the EIP-97 packet engine in the GRX350 and GRX550: AES
  in ECB, CBC, CTR and GCM mode, and SHA-224, SHA-256, SHA-384 and SHA-512
  with and without HMAC. It binds only where the device tree of the board
  enables the engine, and then the kernel prefers it to its own code for
  these algorithms. The two SHA packages are there for the library code
  that HMAC uses for its key.
endef

$(eval $(call KernelPackage,crypto-hw-eip97-xrx500))

define KernelPackage/xrx500-pae
  SUBMENU:=$(NETWORK_DEVICES_MENU)
  TITLE:=Intel xRX500 packet accelerator
  KCONFIG:=CONFIG_INTEL_XRX500_PAE
  FILES:=$(LINUX_DIR)/drivers/net/ethernet/lantiq/xrx500-pae.ko
  DEPENDS:=@TARGET_intel_mips +kmod-dsa-lantiq-gswip-xrx500 +kmod-nf-flow
  AUTOLOAD:=$(call AutoProbe,xrx500-pae)
endef

define KernelPackage/xrx500-pae/description
  Hardware flow offloading for boards that do not use the second switch of
  the SoC for sockets. It routes IPv4 TCP and UDP connections without the
  processor. It does nothing until hardware flow offloading is switched on
  in the firewall.
endef

$(eval $(call KernelPackage,xrx500-pae))
