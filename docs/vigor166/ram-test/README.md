# Memory test for the top of the RAM

The device tree of the Vigor166 leaves the top 32 MiB of its 128 MiB RAM
alone. This directory has the test that showed why, so that the finding can
be checked, on this board or on another one.

## What happened

With all 128 MiB handed to Linux, programs crashed at random, about one run
in 150 of the firewall's rule generator under load, with heap and stack
contents the program had never written. The boot loader itself reports
96 MiB and passes `mem=96M`.

## The test

`ramtop-test.c` is a kernel module that works on memory Linux does not use
(a region reserved with `no-map` in the device tree) and refuses anything
else. In every pass it writes a value that depends on the pass and on the
place to each word, reads everything back and compares. Loading it runs the
test and then fails on purpose, so nothing stays loaded; the result is in
the kernel log.

```
insmod ramtop-test.ko base=0x27f00000 size=0x100000 sec=20 mode=0 cpu=0
dmesg | grep ramtop-test
```

`mode=0` writes and checks through the cache, `mode=1` uncached; the head of
the source has the other modes. `ramtop-test-b.ko`, `-c.ko` and `-d.ko` are
the same test under other names, for several CPUs at once.

## Cached and uncached

A MIPS kernel sees the RAM through two fixed windows. kseg0 goes through the
caches of the CPU, kseg1 goes around them, and both show the same memory, on
this SoC from physical 0x20000000 on. The module uses that to tell where a
write gets lost:

- `mode=0` writes and reads through kseg0, the way every program does. User
  space has no way around the cache, which is why this is a kernel module.
- `mode=1` does the same through kseg1, word by word straight to the RAM.
- `mode=2` writes through the cache, pushes the lines out of it and then
  looks at the RAM through kseg1.

On the Vigor166 only the writes through the cache fail, and what is wrong is
always the first 16 bytes of a cache line. That points at how cache lines
reach the RAM rather than at cells that are bad. More than that is not
known.

## What it found on one Vigor166

- **The last MiB, through the cache:** 26 and 48 wrong blocks in two runs of
  20 seconds on one CPU. A block is the 16 bytes at the start of a cache
  line. It either still has the value of the pass before, so the write was
  lost, or it has the value that belongs 0x200 bytes higher.
- **The same writes uncached:** never a wrong word. Reads alone do not
  change anything either.
- **Five hours on 0x26000000 to 0x27efffff, four CPUs:** 112 wrong blocks on
  nine pages, all of them in 0x27d00000 to 0x27efffff, and none below.
  The pages:

  | Page | Wrong blocks |
  |---------|----|
  | 0x27def | 44 |
  | 0x27eef | 27 |
  | 0x27ded | 14 |
  | 0x27de9 | 8 |
  | 0x27deb | 7 |
  | 0x27eed | 4 |
  | 0x27eff | 4 |
  | 0x27dee | 2 |
  | 0x27dff | 2 |

- **In user space**, a process that writes to nothing but pages of the last
  MiB saw several errors a second, on one CPU with nothing else running.

So the top 3 MiB are affected, the last one about a hundred times more often
than the two below. What causes it is not known. The device tree reserves
the whole 32 MiB that the boot loader leaves out; the image has an
experimental option that reserves the top 8 MiB only.

## Building

Out of tree, against the kernel the image was built from:

```
make -C build_dir/target-*/linux-intel-mips_xrx500/linux-6.18.* \
     M=$PWD/docs/vigor166/ram-test ARCH=mips \
     CROSS_COMPILE=mips-openwrt-linux-musl- modules
```

with `STAGING_DIR` set and the toolchain of the tree in `PATH`.

## On another board

- `RANGE_LO` and `RANGE_HI` in the source are those of the Vigor166 and have
  to be set to the reserved region of the other board.
- The module takes kseg0 and kseg1 to start at physical 0x20000000, as they
  do on the xRX500.
- The region has to be reserved in the device tree that is running. The
  module checks that none of it is System RAM and does nothing otherwise.
