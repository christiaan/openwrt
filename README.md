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
  `aca_fw.bin` from a compatible vendor image, create `/lib/firmware/09AA/`,
  place both there and start the line with `service vrx618-dsl start`.
- **Hardware crypto** is available through the optional
  `kmod-crypto-hw-eip97-xrx500` package for AES, SHA-2 and HMAC-SHA-2.

Development takes place on the `vigor166` branch under
[`intel-mips/xrx500`](target/linux/intel-mips). This port is not part of
official OpenWrt releases.

## Building

The tree is built like any OpenWrt tree. In `make menuconfig` choose

- Target System: Intel MIPS (xRX500 / GRX500)
- Subtarget: XRX500 (GRX350/GRX550)
- Target Profile: DrayTek Vigor166
- Target Images: ramdisk, which gives the image for the first installation

or put these four lines into `.config` and run `make defconfig`:

```
CONFIG_TARGET_intel_mips=y
CONFIG_TARGET_intel_mips_xrx500=y
CONFIG_TARGET_intel_mips_xrx500_DEVICE_draytek_vigor166=y
CONFIG_TARGET_ROOTFS_INITRAMFS=y
```

`make` then leaves two files in `bin/targets/intel-mips/xrx500/`:
`openwrt-intel-mips-xrx500-draytek_vigor166-initramfs-kernel.bin` for the
boot loader's TFTP server and `…-squashfs-sysupgrade.bin` for `sysupgrade`.
LuCI and the crypto package are not part of this default; select `luci` and
`kmod-crypto-hw-eip97-xrx500` if you want them.

After a change of the configuration that touches the kernel, kernel modules
selected or dropped for one, remove
`build_dir/target-*/linux-intel-mips_xrx500` before the next `make`: the DSL
drivers are built outside the kernel tree and are not rebuilt by themselves.

## Hardware crypto

The GRX350 has an EIP-97 crypto engine. With `kmod-crypto-hw-eip97-xrx500`
installed, the kernel uses it for AES (ECB, CBC, CTR, GCM), SHA-224 to SHA-512
and their HMACs, and so does everything on top of the kernel crypto API, kTLS
and MACsec for example.

Throughput in Mbit/s, software → EIP-97, measured on a Vigor166 through the
kernel crypto API, one request at a time:

| Algorithm      | 64 bytes  | 1424 bytes | 16384 bytes |
|----------------|-----------|------------|-------------|
| `gcm(aes)`     | 25 → 45   | 46 → 735   | 47 → 1792   |
| `ctr(aes)`     | 62 → 44   | 73 → 737   | 74 → 1803   |
| `cbc(aes)`     | – → 44    | – → 724    | – → 1764    |
| `sha256`       | 47 → 42   | 111 → 574  | 117 → 844   |
| `hmac(sha256)` | 32 → 28   | 107 → 445  | 116 → 790   |
| `sha512`       | 19 → 41   | 37 → 599   | 39 → 965    |
| `hmac(sha512)` | 10 → 13   | 34 → 240   | 39 → 776    |

With very small requests the fixed cost of a request counts for more than the
data, and software is faster for some algorithms. This build has no software
`cbc(aes)` to compare with.

kTLS, in Mbit/s through a TCP connection from a PC on the LAN port, single
runs. These numbers include TCP and the test program, and TCP alone reaches
140 Mbit/s on this CPU:

| Record layer                                   | Software | EIP-97 |
|------------------------------------------------|----------|--------|
| TLS 1.3 AES-128-GCM, echo, 16 KiB records      | 16       | 60     |
| TLS 1.3 AES-128-GCM, echo, 1424-byte records   | 14       | 55     |
| TLS 1.3 AES-128-GCM, `sendfile`                | 29       | 88     |
| TLS 1.3 AES-256-GCM, `sendfile`                | 25       | 100    |
| TLS 1.2 AES-128-GCM, `sendfile`                | 30       | 85     |

MACsec and IPsec have not been measured.

## Board and serial console

| Top | Bottom |
|-----|--------|
| ![Top side of the Vigor166 board](docs/vigor166/board-top.jpg) | ![Bottom side of the Vigor166 board](docs/vigor166/board-bottom.jpg) |

The GRX350 is under the heat spreader. The VRX618 is the chip marked
`S9394L11` next to the 36 MHz crystal.

The serial console is the four-pin header J1, labelled `VCC CONSOLE` and
fitted ex factory. It runs at 115200 8N1. From pin 1, which the triangle
marks: VCC, TXD, RXD, GND, named as the board sees them, so the board sends
on TXD. Leave VCC unconnected. The installation does not need the console.

![Header J1 with the label VCC CONSOLE](docs/vigor166/j1-console.jpg)

## Acknowledgements

Special thanks to [grische](https://github.com/grische) for the
[OpenWrt xRX500 port](https://github.com/grische/openwrt/tree/intel-mips-xrx500).
The Vigor166 port builds on grische’s work bringing Linux 6.18 and OpenWrt
to the GRX350 and GRX550 for AVM FRITZ!Box devices.

The DSL stack uses [RolandoMagico’s VRX618/VRX619 kernel drivers](https://github.com/RolandoMagico/vrx619-dsl),
based on AVM’s GPL release for the FRITZ!Box 7590 AX. The VRX518 driver
headers and OpenWrt’s [VRX518 DSL control script](https://github.com/openwrt/openwrt/blob/main/package/network/config/ltq-vdsl-vr11-app/files/dsl_control)
helped to interpret firmware messages and configure the line in `vrx618d`.

## Boot log

<details>
<summary>Serial console, 115200 8N1, from the boot loader until the bridges are up (40 s)</summary>

```
ROM VER: 2.1.0
CFG 05
B


Vigor165/166-DrayBoot-v12

interAptiv
cps cpu/ddr run in 600/666 Mhz
96 MiB
multi type
Internal phy firmware version: 0x8548

Size of SPI Flash is : 16384 KB MX25L128XX
image_ugw_flash=0


Boot DrayOS~~
Go~~


OpenWrt kernel loader for MIPS based SoC
Copyright (C) 2011 Gabor Juhos <juhosg@openwrt.org>
Decompressing kernel... done!
Starting kernel at 80500000...

[    0.000000] Linux version 6.18.68 (builder@buildhost) (mips-openwrt-linux-musl-gcc (OpenWrt GCC 15.3.0 toolchain-bbeccc9ec1) 15.3.0, GNU ld (GNU Binutils) 2.46.1) #0 SMP Mon Dec 28 14:21:40 2026
[    0.000000] CPU0 revision is: 0001a120 (MIPS interAptiv (multi))
[    0.000000] MIPS: machine is DrayTek Vigor166
[    0.000000] Coherence Manager IOCU detected
[    0.000000] software DMA cache coherency enforced
[    0.000000] earlycon: lantiq0 at MMIO 0x16600000 (options '')
[    0.000000] printk: legacy bootconsole [lantiq0] enabled
[    0.000000] Initrd not found or empty - disabling initrd
[    0.000000] OF: reserved mem: 0x20000000..0x204fffff (5120 KiB) nomap non-reusable firmware-low@20000000
[    0.000000] OF: reserved mem: 0x25000000..0x25bfffff (12288 KiB) nomap non-reusable cbm-std-pool@25000000
[    0.000000] OF: reserved mem: 0x25c00000..0x25ffffff (4096 KiB) nomap non-reusable cbm-jbo-pool@25c00000
[    0.000000] OF: reserved mem: 0x26000000..0x27ffffff (32768 KiB) nomap non-reusable bootcore@26000000
[    0.000000] vmb-smp: VPE topology {2,2} total 4, 4 released by the firmware
[    0.000000] Primary instruction cache 32kB, VIPT, 4-way, linesize 32 bytes.
[    0.000000] Primary data cache 32kB, 4-way, PIPT, no aliases, linesize 32 bytes
[    0.000000] MIPS secondary cache 128kB, 4-way, linesize 32 bytes.
[    0.000000] Zone ranges:
[    0.000000]   DMA      [mem 0x0000000020000000-0x000000002fffffff]
[    0.000000]   Normal   empty
[    0.000000] Movable zone start for each node
[    0.000000] Early memory node ranges
[    0.000000]   node   0: [mem 0x0000000020000000-0x00000000204fffff]
[    0.000000]   node   0: [mem 0x0000000020500000-0x0000000024ffffff]
[    0.000000]   node   0: [mem 0x0000000025000000-0x0000000027ffffff]
[    0.000000] Initmem setup node 0 [mem 0x0000000020000000-0x0000000027ffffff]
[    0.000000] percpu: Embedded 12 pages/cpu s18928 r8192 d22032 u49152
[    0.000000] Kernel command line: earlycon=lantiq,0x16600000 console=ttyLTQ0,115200n8r
[    0.000000] printk: log buffer data + meta data: 131072 + 409600 = 540672 bytes
[    0.000000] Dentry cache hash table entries: 8192 (order: 3, 32768 bytes, linear)
[    0.000000] Inode-cache hash table entries: 4096 (order: 2, 16384 bytes, linear)
[    0.000000] ebase(0x21338000) should better be in KSeg0
[    0.000000] Writing ErrCtl register=00000000
[    0.000000] Readback ErrCtl register=00000000
[    0.000000] Built 1 zonelists, mobility grouping on.  Total pages: 32768
[    0.000000] mem auto-init: stack:off, heap alloc:off, heap free:off
[    0.000000] SLUB: HWalign=32, Order=0-3, MinObjects=0, CPUs=4, Nodes=1
[    0.000000] rcu: Hierarchical RCU implementation.
[    0.000000] 	Tracing variant of Tasks RCU enabled.
[    0.000000] rcu: RCU calculated value of scheduler-enlistment delay is 25 jiffies.
[    0.000000] RCU Tasks Trace: Setting shift to 2 and lim to 1 rcu_task_cb_adjust=1 rcu_task_cpu_ids=4.
[    0.000000] NR_IRQS: 256
[    0.000000] EIC is off
[    0.000000] VINT is on
[    0.000000] irq-mips-gic: Shared interrupt 20 left to the firmware
[    0.000000] irq-mips-gic: Shared interrupt 21 left to the firmware
[    0.000000] irq-mips-gic: Shared interrupt 85 left to the firmware
[    0.000000] rcu: srcu_init: Setting srcu_struct sizes based on contention.
[    0.000000] clocksource: jiffies: mask: 0xffffffff max_cycles: 0xffffffff, max_idle_ns: 7645041785100000 ns
[    0.000000] CPU Clock: 600000000Hz  mips_hpt_frequency 300000000Hz
[    0.000000] timer_probe: no matching timers found
[    0.000000] clocksource: MIPS: mask: 0xffffffff max_cycles: 0xffffffff, max_idle_ns: 6370868154 ns
[    0.000000] sched_clock: 32 bits at 250 Hz, resolution 4000000ns, wraps every 8589934590000000ns
[    0.004000] Calibrating delay loop... 397.82 BogoMIPS (lpj=795648)
[    0.040000] pid_max: default: 32768 minimum: 301
[    0.056000] Mount-cache hash table entries: 1024 (order: 0, 4096 bytes, linear)
[    0.060000] Mountpoint-cache hash table entries: 1024 (order: 0, 4096 bytes, linear)
[    0.084000] vmb-smp: CCA 5 is coherent, multi-core is fine
[    0.088000] rcu: Hierarchical SRCU implementation.
[    0.092000] rcu: 	Max phase no-delay instances is 1000.
[    0.096000] smp: Bringing up secondary CPUs ...

Outside WAIT got IPI interrupt to launch from cpu 01

 MSG_ID = 01[    0.104000] Primary instruction cache 32kB, VIPT, 4-way, linesize 32 bytes.
[    0.104000] Primary data cache 32kB, 4-way, PIPT, no aliases, linesize 32 bytes
[    0.104000] MIPS secondary cache 128kB, 4-way, linesize 32 bytes.
[    0.104000] CPU1 revision is: 0001a120 (MIPS interAptiv (multi))
[    0.144000] Counter synchronization [CPU#0 -> CPU#1]: passed

Outside WAIT got IPI interrupt to launch from cpu 02

 MSG_ID = 01[    0.152000] Primary instruction cache 32kB, VIPT, 4-way, linesize 32 bytes.
[    0.152000] Primary data cache 32kB, 4-way, PIPT, no aliases, linesize 32 bytes
[    0.152000] MIPS secondary cache 128kB, 4-way, linesize 32 bytes.
[    0.152000] CPU2 revision is: 0001a120 (MIPS interAptiv (multi))
[    0.180000] Counter synchronization [CPU#0 -> CPU#2]: passed

Outside WAIT got IPI interrupt to launch from cpu 03

 MSG_ID = 01[    0.188000] Primary instruction cache 32kB, VIPT, 4-way, linesize 32 bytes.
[    0.188000] Primary data cache 32kB, 4-way, PIPT, no aliases, linesize 32 bytes
[    0.188000] MIPS secondary cache 128kB, 4-way, linesize 32 bytes.
[    0.188000] CPU3 revision is: 0001a120 (MIPS interAptiv (multi))
[    0.216000] Counter synchronization [CPU#0 -> CPU#3]: passed
[    0.220000] smp: Brought up 1 node, 4 CPUs
[    0.224000] Memory: 61124K/131072K available (9039K kernel code, 649K rwdata, 1920K rodata, 1248K init, 225K bss, 68836K reserved, 0K cma-reserved)
[    0.236000] posixtimers hash table entries: 2048 (order: 2, 16384 bytes, linear)
[    0.240000] futex hash table entries: 1024 (32768 bytes on 1 NUMA nodes, total 32 KiB, linear).
[    0.252000] pinctrl core: initialized pinctrl subsystem
[    0.260000] NET: Registered PF_NETLINK/PF_ROUTE protocol family
[    0.264000] thermal_sys: Registered thermal governor 'step_wise'
[    0.272000] hdma: probe entry cid=1 name=dma1tx reg=0x1a100000 irq=17
[    0.280000] hdma: probe entry cid=2 name=dma1rx reg=0x1a200000 irq=34
[    0.284000] hdma: probe entry cid=3 name=dma2tx reg=0x1c100000 irq=47
[    0.288000] hdma: probe entry cid=4 name=dma2rx reg=0x1c200000 irq=64
[    0.308000] usbcore: registered new interface driver usbfs
[    0.312000] usbcore: registered new interface driver hub
[    0.316000] usbcore: registered new device driver usb
[    0.320000] clocksource: Switched to clocksource MIPS
[    0.340000] NET: Registered PF_INET protocol family
[    0.344000] IP idents hash table entries: 2048 (order: 2, 16384 bytes, linear)
[    0.352000] tcp_listen_portaddr_hash hash table entries: 512 (order: 0, 4096 bytes, linear)
[    0.360000] Table-perturb hash table entries: 65536 (order: 6, 262144 bytes, linear)
[    0.368000] TCP established hash table entries: 1024 (order: 0, 4096 bytes, linear)
[    0.376000] TCP bind hash table entries: 1024 (order: 2, 16384 bytes, linear)
[    0.384000] TCP: Hash tables configured (established 1024 bind 1024)
[    0.392000] MPTCP token hash table entries: 256 (order: 0, 4096 bytes, linear)
[    0.396000] UDP hash table entries: 256 (order: 2, 14336 bytes, linear)
[    0.404000] UDP-Lite hash table entries: 256 (order: 2, 14336 bytes, linear)
[    0.412000] NET: Registered PF_UNIX/PF_LOCAL protocol family
[    0.416000] PCI: CLS 0 bytes, default 32
[    0.424000] workingset: timestamp_bits=14 max_order=14 bucket_order=0
[    0.432000] squashfs: version 4.0 (2009/01/31) Phillip Lougher
[    0.436000] jffs2: version 2.2 (NAND) (SUMMARY) (LZMA) (RTIME) (CMODE_PRIORITY) (c) 2001-2006 Red Hat, Inc.
[    0.464000] Serial: 8250/16550 driver, 2 ports, IRQ sharing disabled
[    0.472000] 16600000.serial: ttyLTQ0 at MMIO 0x16600000 (irq = 99, base_baud = 0) is a lantiq,asc
[    0.480000] printk: legacy console [ttyLTQ0] enabled
[    0.480000] printk: legacy console [ttyLTQ0] enabled
[    0.492000] printk: legacy bootconsole [lantiq0] disabled
[    0.492000] printk: legacy bootconsole [lantiq0] disabled
[    0.508000] spi-lantiq-ssc 16800000.spi: Lantiq SSC SPI controller (Rev 9, TXFS 32, RXFS 32, DMA 1)
[    0.516000] spi-nor spi0.1: supply vcc not found, using dummy regulator
[    0.528000] 4 fixed-partitions partitions found on MTD device spi0.1
[    0.532000] Creating 4 MTD partitions on "spi0.1":
[    0.536000] 0x000000000000-0x000000040000 : "bootloader"
[    0.544000] 0x000000040000-0x000000050000 : "uboot-env"
[    0.548000] 0x000000050000-0x000000100000 : "vendor-config"
[    0.556000] 0x000000100000-0x000001000000 : "firmware"
[    0.596000] 2 uimage-fw partitions found on MTD device firmware
[    0.604000] Creating 2 MTD partitions on "firmware":
[    0.608000] 0x000000000000-0x000000380000 : "kernel"
[    0.616000] 0x000000380000-0x000000f00000 : "rootfs"
[    0.620000] mtd: setting mtd5 (rootfs) as root device
[    0.624000] 1 squashfs-split partitions found on MTD device rootfs
[    0.628000] 0x0000007d0000-0x000000f00000 : "rootfs_data"
[    0.648000] cbm: reserved-memory std-pool resolved @ phys 0x25000000 size 0xc00000 (frm_size=2048 frm_num=6144)
[    0.660000] cbm: reserved-memory jumbo-pool resolved @ phys 0x25c00000 size 0x400000 (frm_size=8192 frm_num=512)
[    0.668000] hdma: hdma: TOE/DMA3 DMA_ID=0x04024c0a chans=64 ports=1(post-dec) ver=10
[    0.676000] hdma: hdma: TOE/DMA3 reset done: DMA_CTRL=0x80040202 CPOLL=0x80000180
[    0.684000] cbm: chiptop parity applied (ipt_endian, ifmux)
[    0.688000] cbm: init_fsqm idx=0 frm_num=6144 OFSC=0x000017ff (lsarng=0x17fe0000 ofsq=0x17fe0000)
[    0.696000] cbm: init_fsqm idx=1 frm_num=512 OFSC=0x000001ff (lsarng=0x01fe0000 ofsq=0x01fe0000)
[    0.704000] cbm: init_cbm_basic: PHY ADDR STD 0x25000000
[    0.712000] cbm: init_cbm_basic: PHY ADDR JBO 0x25c00000
[    0.716000] cbm: init basic CBM successfully (jsel=0)
[    0.720000] cbm: post-init FSQM0 OFSC=0x000017ff OFSQ=0x17fe0000
[    0.728000] cbm: post-init FSQM1 OFSC=0x000001ff OFSQ=0x01fe0000
[    0.732000] cbm: post-init SBA_0=0x25000000 JBA_0=0x25c00000 CBM_CTRL=0x00000000
[    0.740000] cbm: EQM DMA ports 5-8 seeded (std + jumbo)
[    0.752000] tmu: probe complete, EPOC zeroed at t=4294892485
[    0.756000] cbm: QIDT whole-table drop-fill done (0x1000 words = qid 255)
[    0.760000] cbm: init_cbm_dqm_cpu_port: idx=2 CFG_CPU_EGP=0x0002010f (EPMAP=2 num_desc=2)
[    0.768000] tmu: egress path built: epn=2 sbid=19 qid=35 (EPMT.EPE=1)
[    0.776000] cbm: CPU ingress QIDT ep0->q35 programmed (512 slots, flowidl 0..1)
[    0.784000] cbm: init_cbm_dqm_cpu_port: idx=1 CFG_CPU_EGP=0x0001010f (EPMAP=1 num_desc=2)
[    0.792000] tmu: egress path built: epn=1 sbid=18 qid=34 (EPMT.EPE=1)
[    0.796000] cbm: init_cbm_dqm_cpu_port: idx=3 CFG_CPU_EGP=0x0003010f (EPMAP=3 num_desc=2)
[    0.804000] tmu: egress path built: epn=3 sbid=20 qid=36 (EPMT.EPE=1)
[    0.812000] cbm: init_cbm_dqm_cpu_port: idx=0 CFG_CPU_EGP=0x0000010f (EPMAP=0 num_desc=0)
[    0.820000] cbm: init_cbm_dqm_cpu_port: idx=1 CFG_CPU_EGP=0x0001010f (EPMAP=1 num_desc=2)
[    0.828000] cbm: init_cbm_dqm_cpu_port: idx=2 CFG_CPU_EGP=0x0002010f (EPMAP=2 num_desc=2)
[    0.836000] cbm: init_cbm_dqm_cpu_port: idx=3 CFG_CPU_EGP=0x0003010f (EPMAP=3 num_desc=2)
[    0.844000] cbm: QIDT ep7->q35 programmed (1024 slots, all dims dontcare)
[    0.852000] cbm: init_cbm_dqm_dma_port: dqp=7 slot=1 CFG_DMA_EGP=0x00070101 (EPMAP=7 DQREQ DQPCEN)
[    0.860000] tmu: egress path built: epn=7 sbid=1 qid=17 (EPMT.EPE=1)
[    0.868000] cbm: dp2 egress preconfigured at probe (deq7/q17/sbid1) before controller enable
[    0.876000] cbm: init_cbm_dqm_dma_port: dqp=8 slot=2 CFG_DMA_EGP=0x00080101 (EPMAP=8 DQREQ DQPCEN)
[    0.884000] tmu: egress path built: epn=8 sbid=2 qid=18 (EPMT.EPE=1)
[    0.892000] cbm: dp3 egress preconfigured at probe (deq8/q18/sbid2) before controller enable
[    0.900000] cbm: controllers enabled (EQM_CTRL=0x00000015 DQM_CTRL=0x00000015)
[    0.904000] cbm: EQM enqueue-delay enabled (EQM_CTRL=0x00000755 want 0x751; DCNTR[0]=0x00000110 want 0x10)
[    0.916000] cbm: init_cbm_dqm_dma_port: dqp=7 slot=1 CFG_DMA_EGP=0x00070101 (EPMAP=7 DQREQ DQPCEN)
[    0.924000] hdma: hdma_port_enable(7): DMA2TX_CBM_P7_CLASS2 CBM-managed, desc@phys 0x1e542000 x2
[    0.932000] hdma: hdma_port_enable(7): opened DMA2TX_CBM_P7_CLASS2 (cid=3 pid=0 nid=2)
[    0.940000] cbm: DMA2TX ch2 opened at probe-end for deq 7 (AVM order)
[    0.948000] cbm: init_cbm_dqm_dma_port: dqp=8 slot=2 CFG_DMA_EGP=0x00080101 (EPMAP=8 DQREQ DQPCEN)
[    0.956000] hdma: hdma_port_enable(8): DMA2TX_CBM_P8_CLASS3 CBM-managed, desc@phys 0x1e543000 x2
[    0.964000] hdma: hdma_port_enable(8): opened DMA2TX_CBM_P8_CLASS3 (cid=3 pid=0 nid=3)
[    0.972000] cbm: DMA2TX ch3 opened at probe-end for deq 8 (AVM order)
[    0.980000] cbm: EQM RX chan 67108878 opened (cbm_port 5, std)
[    0.984000] cbm: EQM RX chan 67108879 opened (cbm_port 6, std)
[    0.992000] cbm: EQM RX chan 67108894 opened (cbm_port 5, jumbo)
[    0.996000] cbm: EQM RX chan 67108895 opened (cbm_port 6, jumbo)
[    1.004000] cbm: EQM RX chan 33554432 opened (cbm_port 7, std)
[    1.008000] cbm: EQM RX chan 33554437 opened (cbm_port 8, std)
[    1.016000] cbm: EQM RX chan 33554438 opened (cbm_port 7, jumbo)
[    1.020000] cbm: EQM RX chan 33554443 opened (cbm_port 8, jumbo)
[    1.028000] xrx500-buffer-manager 1e700000.ethernet: 1e700000.ethernet: CBM XRX500 ready (reserved-memory pools 18MiB std / 8MiB jbo)
[    1.040000] xrx500-cbm 1e700000.ethernet:ethernet@0: std-pool at 0x25000000, 6144 segments of 2048 bytes
[    1.048000] xrx500-cbm 1e700000.ethernet:ethernet@0: jumbo-pool at 0x25c00000, 512 segments of 8192 bytes
[    1.056000] xrx500-cbm 1e700000.ethernet:ethernet@0: return port 0: 0x00000107 -> 0x0000010f
[    1.068000] xrx500-cbm 1e700000.ethernet:ethernet@0: return port 1: 0x00010107 -> 0x0001010f
[    1.076000] xrx500-cbm 1e700000.ethernet:ethernet@0: return port 2: 0x00020107 -> 0x0002010f
[    1.084000] xrx500-cbm 1e700000.ethernet:ethernet@0: return port 3: 0x00030107 -> 0x0003010f
[    1.092000] xrx500-cbm 1e700000.ethernet:ethernet@0: dequeue port 7 configured (0x00070101)
[    1.100000] xrx500-cbm 1e700000.ethernet:ethernet@0: egress path: port 7 block 1 queue 17 input 8
[    1.108000] xrx500-cbm 1e700000.ethernet:ethernet@0: dequeue port 8 configured (0x00080101)
[    1.116000] xrx500-cbm 1e700000.ethernet:ethernet@0: egress path: port 8 block 2 queue 18 input 16
[    1.124000] xrx500-cbm 1e700000.ethernet:ethernet@0: dequeue port 9 configured (0x00090101)
[    1.132000] xrx500-cbm 1e700000.ethernet:ethernet@0: egress path: port 9 block 3 queue 19 input 24
[    1.144000] xrx500-cbm 1e700000.ethernet:ethernet@0: dequeue port 10 configured (0x000a0101)
[    1.152000] xrx500-cbm 1e700000.ethernet:ethernet@0: egress path: port 10 block 4 queue 20 input 32
[    1.160000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 2: control 0x00010501 base 0x1e542000 length 2
[    1.168000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 3: control 0x00010701 base 0x1e543000 length 2
[    1.180000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 4: control 0x00010900 base 0x00000000 length 0
[    1.188000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 4 descriptor base 0x00000000, expected 0x1e544000
[    1.200000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 4 descriptor length 0, expected 2
[    1.208000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 4 is off
[    1.216000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 5: control 0x00010b00 base 0x00000000 length 0
[    1.224000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 5 descriptor base 0x00000000, expected 0x1e545000
[    1.232000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 5 descriptor length 0, expected 2
[    1.244000] xrx500-cbm 1e700000.ethernet:ethernet@0: channel 5 is off
[    1.252000] xrx500-cbm 1e700000.ethernet:ethernet@0: cbm0 port 2 on queue 1: dequeue 7 traffic queue 17 channel 2
[    1.260000] xrx500-cbm 1e700000.ethernet:ethernet@0: cbm0 port 3 on queue 2: dequeue 8 traffic queue 18 channel 3
[    1.268000] xrx500-cbm 1e700000.ethernet:ethernet@0: cbm0 port 4 on queue 3: dequeue 9 traffic queue 19 channel 4
[    1.280000] xrx500-cbm 1e700000.ethernet:ethernet@0: cbm0 port 5 on queue 4: dequeue 10 traffic queue 20 channel 5
[    1.292000] xrx500-cbm 1e700000.ethernet:ethernet@0: cbm0 ready, 6100 free segments
[    1.312000] grx500-wdt: tick rate measured 599971800 Hz, clk 600000000 Hz (delta -47 ppm)
[    1.316000] grx500-wdt: max_hw_heartbeat_ms=6442 pretimeout=7 initial0=0xffffffff
[    1.324000] grx500-wdt: RCU_IAP_WDT_RST_EN readback=0x0000000f
[    1.332000] grx500-wdt: RCU_IAP_WDT_RST_STAT=0x80000008 bootstatus=0x20
[    1.336000] grx500-wdt: VP0 WD_CONFIG0=0x00000022 after writing WDINTR back: WDINTR reads 0 after writing 1 (write-1-to-clear, or not implemented)
[    1.348000] grx500-wdt: VP1 WD_CONFIG0=0x00000022 after writing WDINTR back: WDINTR reads 0 after writing 1 (write-1-to-clear, or not implemented)
[    1.364000] grx500-wdt: VP2 WD_CONFIG0=0x00000022 after writing WDINTR back: WDINTR reads 0 after writing 1 (write-1-to-clear, or not implemented)
[    1.376000] grx500-wdt: VP3 WD_CONFIG0=0x00000022 after writing WDINTR back: WDINTR reads 0 after writing 1 (write-1-to-clear, or not implemented)
[    1.388000] grx500-wdt: pretimeout irq 106
[    1.396000] NET: Registered PF_INET6 protocol family
[    1.408000] Segment Routing with IPv6
[    1.408000] In-situ OAM (IOAM) with IPv6
[    1.412000] NET: Registered PF_PACKET protocol family
[    1.420000] 8021q: 802.1Q VLAN Support v1.8
[    1.472000] intel-gw-pcie 18e00000.pcie: host bridge /pcie@18e00000 ranges:
[    1.480000] intel-gw-pcie 18e00000.pcie:      MEM 0x00bc000000..0x00beffffff -> 0x00bc000000
[    1.488000] intel-gw-pcie 18e00000.pcie: config reg[1] 0xbf000000 == cpu 0xbf000000
[    1.488000] ; no fixup was ever needed for this devicetree
[    1.500000] intel-gw-pcie 18e00000.pcie: chiptop endian 0x4c: 0x0000e221 (in bit 13 swap 1, out bit 12 swap 0)
[    1.724000] intel-gw-pcie 18e00000.pcie: PCIe Gen.2 x1 link up
[    1.728000] intel-gw-pcie 18e00000.pcie: No iATU regions found
[    1.832000] intel-gw-pcie 18e00000.pcie: PCIe Gen.2 x1 link up
[    1.836000] intel-gw-pcie 18e00000.pcie: PCI host bridge to bus 0002:00
[    1.840000] pci_bus 0002:00: root bus resource [bus 00-07]
[    1.848000] pci_bus 0002:00: root bus resource [mem 0xbc000000-0xbeffffff]
[    1.852000] pci 0002:00:00.0: [1bef:0030] type 01 class 0x060400 PCIe Root Port
[    1.860000] pci_bus 0002:00: 2-byte config write to 0002:00:00.0 offset 0x4 may corrupt adjacent RW1C bits
[    1.872000] pci 0002:00:00.0: PCI bridge to [bus 01-ff]
[    1.876000] pci 0002:00:00.0:   bridge window [io  0x0000-0x0fff]
[    1.880000] pci 0002:00:00.0:   bridge window [mem 0x00000000-0x000fffff]
[    1.888000] pci 0002:00:00.0:   bridge window [mem 0x00000000-0x000fffff pref]
[    1.896000] pci 0002:00:00.0: supports D1 D2
[    1.900000] pci 0002:00:00.0: PME# supported from D0 D1 D3hot D3cold
[    1.908000] pci 0002:01:00.0: [8086:09aa] type 00 class 0x028000 PCIe Endpoint
[    1.916000] pci_bus 0002:01: 2-byte config write to 0002:01:00.0 offset 0x4 may corrupt adjacent RW1C bits
[    1.924000] pci 0002:01:00.0: BAR 0 [mem 0x00000000-0x007fffff]
[    1.932000] pci 0002:01:00.0: supports D1 D2
[    1.936000] pci 0002:01:00.0: PME# supported from D0 D1 D3hot D3cold
[    1.940000] pci 0002:00:00.0: PCI bridge to [bus 01-07]
[    1.944000] pci_bus 0002:01: busn_res: [bus 01-07] end is updated to 01
[    1.952000] pci 0002:00:00.0: disabling bridge window [mem 0x00000000-0x000fffff pref] to [bus 01] (unused)
[    1.960000] pci 0002:00:00.0: bridge window [mem 0xbc000000-0xbc7fffff]: assigned
[    1.968000] pci 0002:00:00.0: bridge window [io  size 0x1000]: can't assign; no space
[    1.976000] pci 0002:00:00.0: bridge window [io  size 0x1000]: failed to assign
[    1.984000] pci 0002:00:00.0: bridge window [io  size 0x1000]: can't assign; no space
[    1.992000] pci 0002:00:00.0: bridge window [io  size 0x1000]: failed to assign
[    2.000000] pci 0002:01:00.0: BAR 0 [mem 0xbc000000-0xbc7fffff]: assigned
[    2.008000] pci 0002:00:00.0: PCI bridge to [bus 01]
[    2.012000] pci 0002:00:00.0:   bridge window [mem 0xbc000000-0xbc7fffff]
[    2.016000] pci_bus 0002:00: Some PCI device resources are unassigned, try booting with pci=realloc
[    2.028000] pci_bus 0002:00: resource 4 [mem 0xbc000000-0xbeffffff]
[    2.032000] pci_bus 0002:01: resource 0 [io  size 0x1000]
[    2.040000] pci_bus 0002:01: resource 1 [mem 0xbc000000-0xbc7fffff]
[    2.044000] pci_bus 0002:01: resource 2 [mem 0x00000000-0x000fffff pref disabled]
[    2.056000] clk: Disabling unu[    2.056000] check access for rdinit=/init failed: -2, ignoring
[    2.076000] VFS: Mounted root (squashfs filesystem) readonly on device 31:5.
[    2.084000] Freeing unused kernel: 1248k freed
[    2.088000] This architecture does not have kernel memory protection.
[    2.096000] Run /sbin/init as init process
[    3.172000] random: crng init done
[    3.336000] init: Console is alive
[    3.340000] init: - watchdog -
[    3.344000] init: Watchdog has previously reset the system
[    4.520000] kmodloader: loading kernel modules from /etc/modules-boot.d/*
[    4.652000] gpio_button_hotplug: loading out-of-tree module taints kernel.
[    5.392000] gswip-xrx500 1c000000.switch: configuring for fixed/internal link mode
[    5.400000] gswip-xrx500 1c000000.switch: Link is Up - 1Gbps/Full - flow control off
[    5.408000] gswip-xrx500 1c000000.switch lan1 (uninitialized): PHY [1c000000.switch-mii:02] driver [Intel XWAY PHY11G (xRX v1.2 integrated)] (irq=POLL)
[    5.428000] gswip-xrx500 1c000000.switch lan2 (uninitialized): PHY [1c000000.switch-mii:03] driver [Intel XWAY PHY11G (xRX v1.2 integrated)] (irq=POLL)
[    5.444000] xrx500-cbm 1e700000.ethernet:ethernet@0 cbm0: entered promiscuous mode
[    5.448000] DSA: tree 0 setup
[    5.452000] gswip-xrx500 1c000000.switch: probed GSWIP version 30 mod 0
[    5.468000] kmodloader: done loading kernel modules from /etc/modules-boot.d/*
[    5.484000] init: - preinit -
[    8.320000] xrx500-cbm 1e700000.ethernet:ethernet@0 cbm0: receive ring at 0x21e29000: 256 descriptors of 1544 bytes, offset 0
[    8.332000] xrx500-cbm 1e700000.ethernet:ethernet@0 cbm0: receive channel taken, engine at 0x21e29000
[    8.340000] gswip-xrx500 1c000000.switch lan1: configuring for phy/internal link mode
Press the [f] key and hit [enter] to enter failsafe mode
Press the [1], [2], [3] or [4] key and hit [enter] to select the debug level
[   12.916000] jffs2: notice: (522) jffs2_build_xattr_subsystem: complete building xattr subsystem, 35 of xdatum (34 unchecked, 1 orphan) and 48 of xref (1 dead, 0 orphan) found.
[   12.944000] mount_root: switching to jffs2 overlay
[   13.004000] overlayfs: upper fs does not support tmpfile.
[   13.076000] urandom-seed: Seeding with /etc/urandom.seed
[   14.164000] procd: - early -
[   14.164000] procd: - watchdog -
[   14.168000] procd: Watchdog has previously reset the system
[   14.904000] procd: - watchdog -
[   14.904000] procd: Watchdog has previously reset the system
[   14.916000] procd: - ubus -
[   15.076000] procd: - init -
Please press Enter to activate this console.
[   16.992000] kmodloader: loading kernel modules from /etc/modules.d/*
[   17.636000] urngd: v1.0.2 started.
[   18.304000] IFXOS, Version 1.7.1 (c) Copyright 2009, Lantiq Deutschland GmbH
[   18.344000] MACsec IEEE 802.1AE
[   18.352000] NET: Registered PF_ATMPVC protocol family
[   18.356000] NET: Registered PF_ATMSVC protocol family
[   18.376000] i2c_dev: i2c /dev entries driver
[   18.636000] PPP generic driver version 2.4.2
[   18.644000] NET: Registered PF_PPPOX protocol family
[   18.672000] kmodloader: done loading kernel modules from /etc/modules.d/*
[   29.756000] VRX618 PCI EP Driver, Version 1.2.1
[   29.760000] (c) Copyright 2016, Intel Deutschland GmbH
[   29.764000] drv_vrx618_ep_init - use PCIe Vendor=8086, Device=0x09AA
[   29.772000] drv_vrx618_ep_probe - enter
[   29.772000] vrx618_ep 0002:01:00.0: enabling device (0000 -> 0002)
[   29.780000] platform_device_pmi_setup - enter
[   29.784000] pmi_platform_data_set_v3 - enter
[   29.788000] pmi_platform_data_set_v3 - register PMI Platform device
[   29.796000]    PMI Dev: phy_addr=52f6a870 phy_mem_size__byte=8388608 (0x800000)
[   29.804000]             virt_addr=2087afd5 irq=0
[   29.808000]             pci_vendor_id=0x8086 pci_device_id=0x09AA
[   29.812000] platform_device_pmi_setup - register PMI platform device
[   29.820000] platform_device_datapath_setup - enter
[   29.824000] dp_platform_data_set_v3 - enter
[   29.828000] dp_platform_data_set_v3 - register Datapath Platform device
[   29.836000]    PMI Dev: phy_addr=0x52f6a870 phy_mem_size__byte=8388608 (0x800000)
[   29.840000]             virt_addr=0x2087afd5 irq=n/a
[   29.848000]             pci_vendor_id=0x8086 pci_device_id=0x09AA
[   29.852000] platform_device_datapath_setup - register datapath platform device
[   30.028000] DSL PMI Driver, Version 1.4.5
[   30.032000] (c) Copyright 2016, Intel Deutschland GmbH
[   30.040000] PMI[--]: pmi_platform_probe (v3) - Platform Data: vrx618_pmi
[   30.044000] 	struct_size=48, vers_cntrl=0x00000003, pci_vendor_id=0x8086, pci_device_id=0x9AA
[   30.052000] 	p_phy_addr=0xBC000000, p_virt_addr=0xFC000000, phy_mem_size__byte=0x800000, irq=0
[   32.572000] xrx500-cbm 1e700000.ethernet:ethernet@0 cbm0: receive ring at 0x22a21000: 256 descriptors of 1544 bytes, offset 0
[   32.580000] xrx500-cbm 1e700000.ethernet:ethernet@0 cbm0: receive channel taken, engine at 0x22a21000
[   32.596000] gswip-xrx500 1c000000.switch lan2: configuring for phy/internal link mode
[   32.620000] br-dsl: port 1(lan2.8) entered blocking state
[   32.624000] br-dsl: port 1(lan2.8) entered disabled state
[   32.632000] lan2.8: entered allmulticast mode
[   32.636000] gswip-xrx500 1c000000.switch lan2: entered allmulticast mode
[   32.640000] xrx500-cbm 1e700000.ethernet:ethernet@0 cbm0: entered allmulticast mode
[   32.652000] lan2.8: entered promiscuous mode
[   32.652000] gswip-xrx500 1c000000.switch lan2: entered promiscuous mode
[   33.092000] gswip-xrx500 1c000000.switch lan1: configuring for phy/internal link mode
[   33.104000] br-lan: port 1(lan1) entered blocking state
[   33.108000] br-lan: port 1(lan1) entered disabled state
[   33.112000] gswip-xrx500 1c000000.switch lan1: entered allmulticast mode
[   33.156000] gswip-xrx500 1c000000.switch lan1: entered promiscuous mode
[   33.928000] br-lan: port 1(lan1) entered disabled state
[   34.776000] VRX618 Driver DataPath, Version 1.1.9
[   34.780000] (c) Copyright 2019, Intel Deutschland GmbH
[   34.788000] DSL_DP(dp_platform_data_get_v3) - Platform Data (Vers V3): aca_datapath
[   34.792000] 	struct_size=48, vers_cntrl=0x3X
[   34.796000] 	pci_vendor_id=0x8086, pci_device_id=0x9AA
[   34.800000] 	phy_addr=0x52f6a870, phy_mem_size__byte=0x800000, virt_addr=0x2087afd5
[   35.816000] DSL_DP(ctx_setup__hif_const_init):
[   35.816000]   soc_cfg TXIN:  byte_swap=1, host_desc_num=32, pd_size_in_dw=2
[   35.824000]   soc_cfg TXOUT: byte_swap=1, host_desc_num=32, pd_size_in_dw=2
[   35.832000]   soc_cfg RXIN: byte_swap=1, host_desc_num=32, pd_size_in_dw=1
[   35.840000]   soc_cfg RXOUT: byte_swap=1, host_desc_num=32, pd_size_in_dw=2
[   35.856000] DSL_DP(fw_parse__reg_section) - Sec_ID=0x00000001, len=1, p_fw_sec_base=0x0000001C
[   35.864000] DSL_DP(fw_parse__reg_section) - Sec_ID=0x00000002, len=2, p_fw_sec_base=0x0000002C
[   35.872000] DSL_DP(fw_parse__reg_section) - Sec_ID=0x00000003, len=3, p_fw_sec_base=0x00000044
[   35.888000] DSL_DP(aca_dma_init__desc_list_clear): p_fw_info->chan_num=8)
[   35.892000] 	ch_id=0x0, dbase=0xBC000000 + 0x0014E000, dlen=8
[   35.900000] 	ch_id=0x1, dbase=0xBC000000 + 0x0014E008, dlen=8
[   35.904000] 	ch_id=0x2, dbase=0xBC000000 + 0x0014E010, dlen=8
[   35.908000] 	ch_id=0x3, dbase=0xBC000000 + 0x0014E018, dlen=8
[   35.916000] 	ch_id=0x4, dbase=0xBC000000 + 0x0014E030, dlen=8
[   35.920000] 	ch_id=0x5, dbase=0xBC000000 + 0x0014E038, dlen=8
[   35.928000] 	ch_id=0x6, dbase=0xBC000000 + 0x0014E020, dlen=8
[   35.932000] 	ch_id=0x7, dbase=0xBC000000 + 0x0014E028, dlen=8
[   35.940000] DSL_DP(aca_dma_init__channel): p_fw_info->chan_num=8)
[   35.944000] 	ch_id=0x0, dbase=0xBC000000 + 0x0014E000, dlen=1
[   35.952000] 	ch_id=0x1, dbase=0xBC000000 + 0x0014E008, dlen=1
[   35.956000] 	ch_id=0x2, dbase=0xBC000000 + 0x0014E010, dlen=1
[   35.960000] 	ch_id=0x3, dbase=0xBC000000 + 0x0014E018, dlen=1
[   35.968000] 	ch_id=0x4, dbase=0xBC000000 + 0x0014E030, dlen=1
[   35.972000] 	ch_id=0x5, dbase=0xBC000000 + 0x0014E038, dlen=1
[   35.980000] 	ch_id=0x6, dbase=0xBC000000 + 0x0014E020, dlen=1
[   35.984000] 	ch_id=0x7, dbase=0xBC000000 + 0x0014E028, dlen=1
[   35.992000] DSL_DP(aca_hw_write__hif_rx_buf_list): Data - (0x23ADD000 0x23ADD800 0x23ADE000 ...)
[   36.000000] dsl_dp dsl_dp_0 ptm0: software path started: polling every 250 us, at most 31 packets with the chip, byte queue limits on, empty ring entries are skipped after 100 ms, ACA restart after 30 s without returned buffers
[   36.044000] br-dsl: port 2(ptm0.7) entered blocking state
[   36.048000] br-dsl: port 2(ptm0.7) entered disabled state
[   36.052000] ptm0.7: entered allmulticast mode
[   36.056000] dsl_dp dsl_dp_0 ptm0: entered allmulticast mode
[   36.064000] ptm0.7: entered promiscuous mode
[   36.068000] dsl_dp dsl_dp_0 ptm0: entered promiscuous mode
[   37.184000] gswip-xrx500 1c000000.switch lan1: Link is Up - 1Gbps/Full - flow control rx/tx
[   37.192000] br-lan: port 1(lan1) entered blocking state
[   39.568000] br-lan: port 1(lan1) entered learning state
[   39.572000] br-lan: port 1(lan1) entered forwarding state



BusyBox v1.38.0 (2026-05-13 02:19:59 UTC) built-in shell (ash)

  _______                     ________        __
 |       |.-----.-----.-----.|  |  |  |.----.|  |_
 |   -   ||  _  |  -__|     ||  |  |  ||   _||   _|
 |_______||   __|_____|__|__||________||__|  |____|
          |__| W I R E L E S S   F R E E D O M
 -----------------------------------------------------
 OpenWrt SNAPSHOT, r0+39807-f89a20c860
 -----------------------------------------------------
root@Vigor166:~#
```

</details>
