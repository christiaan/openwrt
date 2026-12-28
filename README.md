# OpenWrt for the DrayTek Vigor166

This experimental OpenWrt port runs on the Intel/Lantiq GRX350 and uses the
built-in MaxLinear VRX618 DSL modem. On a VDSL2 profile 35b line with vectoring,
the Vigor166 synced at **265 Mbit/s downstream and 45 Mbit/s upstream**.

The open-source [vrx618d](package/network/config/vrx618-dsl-control) daemon
brings up the DSL line, reconnects after a drop and exposes line statistics
to LuCI and `ubus`.

- **Installation** uses the original DrayBoot TFTP server. No serial console
  or bootloader changes are required.
  [Installation and recovery notes](https://github.com/tcharp/openwrt/commit/d2322b91)
- **DSL firmware** must be supplied separately. Extract `xcpe_fw.bin` and
  `aca_fw.bin` from a compatible vendor image and place both in `/lib/firmware/09AA/`.
- **Hardware crypto** is available through the optional
  `kmod-crypto-hw-eip97-xrx500` package for AES, SHA-2 and HMAC-SHA-2.

Development takes place on the `vigor166` branch under
[`intel-mips/xrx500`](target/linux/intel-mips). This port is not part of
official OpenWrt releases.

## Acknowledgements

Special thanks to [grische](https://github.com/grische) for the
[OpenWrt xRX500 port](https://github.com/grische/openwrt/tree/intel-mips-xrx500).
The Vigor166 port builds on grische’s work bringing Linux 6.18 and OpenWrt
to the GRX350 and GRX550 for AVM FRITZ!Box devices.

The DSL stack uses [RolandoMagico’s VRX618/VRX619 kernel drivers](https://github.com/RolandoMagico/vrx619-dsl),
based on AVM’s GPL release for the FRITZ!Box 7590 AX. The VRX518 driver
headers and OpenWrt’s [VRX518 DSL control script](https://github.com/openwrt/openwrt/blob/main/package/network/config/ltq-vdsl-vr11-app/files/dsl_control)
helped us interpret firmware messages and configure the line in `vrx618d`.
