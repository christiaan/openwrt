# OpenWrt for the DrayTek Vigor2765ac

This experimental OpenWrt port runs on the Intel/Lantiq GRX500 of the
Vigor2765ac. It is not part of the official OpenWrt releases, and it has been
tested on **one unit**. It is five commits on top of the
[`vigor166` branch of tcharp](https://github.com/tcharp/openwrt/tree/vigor166),
which builds on the
[xRX500 port of grische](https://github.com/grische/openwrt/tree/intel-mips-xrx500).

This branch is for the Vigor2765ac. For the Vigor166, use the branch of tcharp.

## What works

| Part | State |
|---|---|
| CPU and memory | 4 threads, 256 MiB |
| Ethernet | All four sockets, 1 Gbit/s. P1 to P3 are `lan1` to `lan3`, WAN/P4 is `lan4` |
| Wi-Fi | 2.4 and 5 GHz (MT7615), with the calibration data of the unit |
| Start from flash, `sysupgrade` | Work, settings are kept |
| Temperature sensor | Works |
| DSL | **Does not work**, there is no driver in this build. The chip, a VRX518, is held in reset; the device tree tells how to enable it |
| WPS button | A short press switches Wi-Fi on or off. WPS itself is not included |
| Reset button | A tap restarts. Holding it for 5 seconds erases all settings; that part is not tested |
| LEDs | P1 to P4 show link and traffic. WPS blinks green while starting, yellow in failsafe mode. 2.4G and 5G follow the radios, not tested yet. USB stays off, PWR is always on |
| USB | Not tested |

Speed as an access point, between cable and Wi-Fi, with a laptop next to the
router: 300-420 Mbit/s on 5 GHz (80 MHz) and about 110 Mbit/s on 2.4 GHz (20 MHz).

All four sockets are in the LAN. There is no WAN interface until you make one.

The boot loader reports 224 MiB of memory. On the Vigor166, writes to the top
of the memory get lost. On this unit the top 32 MiB passed a test of nine
hours, so all 256 MiB are used.

## Building

The tree is built like any OpenWrt tree. Put these lines into `.config` and run
`make defconfig` and `make`:

```
CONFIG_TARGET_intel_mips=y
CONFIG_TARGET_intel_mips_xrx500=y
CONFIG_TARGET_intel_mips_xrx500_DEVICE_draytek_vigor2765ac=y
CONFIG_TARGET_ROOTFS_INITRAMFS=y
```

The images are in `bin/targets/intel-mips/xrx500`. The web interface is not
included; select the package `luci` after installing the feeds.

## Installing

**Installing overwrites the first of the two vendor firmware copies.** Going
back to the vendor firmware has not been tried. The other copy, the settings
and the boot loader are read-only in OpenWrt.

It needs no serial console, only a cable and a TFTP client.

1. Connect the computer to P1, P2 or P3 and give it an address in
   192.168.1.0/24, for example 192.168.1.10.
2. Hold the reset key, switch the power on and let go after about ten seconds.
   The boot loader now waits as a TFTP server at 192.168.1.1.
3. Send the initramfs image as `v27650.bin`:

   ```
   curl -T openwrt-intel-mips-xrx500-draytek_vigor2765ac-initramfs-kernel.bin \
        tftp://192.168.1.1/v27650.bin
   ```

   It starts from RAM; SSH answers at 192.168.1.1 after about a minute.
   Nothing is installed yet, a power cycle returns to the vendor firmware.
4. **Make a backup of all flash partitions** (see `/proc/mtd`) and keep it on
   the computer. `nanddump` is in the image. The backup contains passwords and
   the calibration of your unit, so do not share it.
5. Copy the sysupgrade image to the router and install it. Keep the power on.

   ```
   scp -O openwrt-intel-mips-xrx500-draytek_vigor2765ac-squashfs-sysupgrade.bin \
       root@192.168.1.1:/tmp/fw.bin
   ssh root@192.168.1.1 sysupgrade -n /tmp/fw.bin
   ```

The router restarts into OpenWrt at 192.168.1.1, without a password and with
Wi-Fi off.

**When it does not start:** steps 2 and 3 work again, as the boot loader is not
changed.

**Do not send other files in the recovery mode.** The boot loader accepts vendor
images that erase the whole flash.

What was tested: these steps on one unit locked to the firmware of a provider,
the first time with an earlier version and the serial console connected.
Starting from RAM without the console and upgrading over the network were
tested with this version.

## Board and serial console

![The Vigor2765ac without its cover](docs/vigor2765ac/board-top.jpg)

The SoC, the memory and most other chips are under the heat sink, which was
not removed. The board is marked `V2765-V0F`.

**Installing does not need the serial console.** It is the four-pin header J1,
labelled `VCC CONSOLE`, at 115200 8N1. Use an adapter for 3.3 V.

| Pin | Use |
|---|---|
| 1, at the triangle and the edge of the board | VCC. **Leave it unconnected** |
| 2 | The router receives: TXD of the adapter |
| 3 | The router sends: RXD of the adapter |
| 4, next to the `E` of `CONSOLE` | GND, the black wire in the photo |

![Header J1 with an adapter on pins 2 to 4](docs/vigor2765ac/j1-console.jpg)

## Acknowledgements

Thanks to [tcharp](https://github.com/tcharp) for the Vigor166, including the
loader this port starts with, and to [grische](https://github.com/grische) for
the xRX500 port.
