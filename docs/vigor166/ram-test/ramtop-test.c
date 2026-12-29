// SPDX-License-Identifier: GPL-2.0-only
/*
 * Memory test in the kernel on a region of RAM that Linux does NOT use
 * (reserved, no-map), for example the last MiB of the DrayTek Vigor166
 * (0x27f00000). It writes to nothing but that region.
 *
 * Copyright (C) 2026 Marc Torlo <github@torlo.de>
 *
 * Written to find out what the lost writes at the top of the RAM of the
 * Vigor166 depend on: with that region handed to Linux, programs crashed at
 * random. See README.md next to this file for what it found.
 *
 *   insmod ramtop-test.ko [base=0x27f00000] [size=0x100000] [sec=20]
 *                         [mode=0] [cpu=-1] [step=4]
 *   mode 0   write and check through the cache (kseg0)
 *   mode 1   write and check uncached (kseg1)
 *   mode 2   write through the cache, push it out of the cache by reading
 *            other memory, check uncached (is it in the RAM?)
 *   mode 3   fill once uncached, then only read uncached
 *   mode 4   like 1, but before each write a word at the address
 *            (target XOR partner) is read uncached: forces a change of the
 *            row (or bank) in the RAM chip before every write
 *   step     distance of the words written, in bytes (4 = every word)
 * At the end the log has a line "PAGE" for each page with wrong blocks and
 * their number (256 pages at most).
 * Several at once: ramtop-test-b.ko, -c.ko and -d.ko are the same test under
 * another module name (a module cannot be loaded twice at a time).
 * Loading takes sec seconds and always ends with -EAGAIN (nothing stays
 * loaded); the result is in the kernel log.
 *
 * The addresses are those of the segment layout of this SoC: kseg0
 * 0x80000000 and kseg1 0xa0000000 both point to physical 0x20000000.
 * RANGE_LO and RANGE_HI keep the test within the region meant for it; they
 * are those of the Vigor166 and have to be set for another board.
 */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/smp.h>
#include <asm/cacheflush.h>
#include <asm/io.h>

#define RANGE_LO 0x26000000UL
#define RANGE_HI 0x28000000UL

static unsigned long base = 0x27f00000;
static unsigned long size = 0x100000;
static int sec = 20, mode, cpu = -1, step = 4;
static unsigned long partner = 0x100000;
module_param(partner, ulong, 0444);
module_param(base, ulong, 0444);
module_param(size, ulong, 0444);
module_param(sec, int, 0444);
module_param(mode, int, 0444);
module_param(cpu, int, 0444);
module_param(step, int, 0444);

#define RAMPHYS 0x20000000UL

static volatile u32 flush_buf[512 * 1024 / 4];

/* Map of the errors: for each page with wrong blocks their number, logged at the end */
#define MAP_MAX 256
static struct { u32 pfn, n, shifted; } map[MAP_MAX];
static unsigned int map_n, map_full;

static void note(u32 pfn, bool shifted)
{
	unsigned int k;

	for (k = 0; k < map_n; k++)
		if (map[k].pfn == pfn)
			break;
	if (k == map_n) {
		if (map_n == MAP_MAX) {
			map_full++;
			return;
		}
		map[map_n++].pfn = pfn;
	}
	map[k].n++;
	if (shifted)
		map[k].shifted++;
}

static inline u32 value(u32 gen, u32 idx)
{
	return (gen << 20) ^ (idx * 0x9e3779b1u) ^ 0xa5000000u;
}

static int __init ramtop_init(void)
{
	volatile u32 *c = (volatile u32 *)(0x80000000UL + (base - RAMPHYS));
	volatile u32 *u = (volatile u32 *)(0xa0000000UL + (base - RAMPHYS));
	volatile u32 *w = (mode == 1 || mode == 3 || mode == 4) ? u : c;
	volatile u32 *ram = (volatile u32 *)0xa0000000UL;
	u32 sink = 0;
	volatile u32 *r = mode ? u : c;
	u32 n = size / 4, st = step / 4, i, gen = 1;
	unsigned long end = jiffies + sec * HZ, passes = 0;
	unsigned long wrong = 0, events = 0, shifted = 0, stale = 0, other = 0;
	unsigned int reported = 0;

	if (base < RANGE_LO || base + size > RANGE_HI || st < 1) {
		pr_err("ramtop-test: the region has to lie within RANGE_LO..RANGE_HI of the source\n");
		return -EINVAL;
	}
	/* Only memory that Linux does not use: with a smaller reservation in
	 * the device tree a part of the range belongs to the kernel. */
	for (i = 0; i < size; i += PAGE_SIZE)
		if (page_is_ram((base + i) >> PAGE_SHIFT)) {
			pr_err("ramtop-test: %08lx belongs to Linux (System RAM), no test\n",
			       base + i);
			return -EBUSY;
		}
	if (cpu >= 0)
		set_cpus_allowed_ptr(current, cpumask_of(cpu));
	pr_info("ramtop-test: base %08lx size %lx mode %d cpu %d step %d, %d s\n",
		base, size, mode, raw_smp_processor_id(), step, sec);

	while (time_before(jiffies, end)) {
		if (mode != 3 || !passes)
			for (i = 0; i < n; i += st) {
				if (mode == 4)
					sink += ram[(((base - RAMPHYS) + i * 4) ^ partner) / 4];
				w[i] = value(gen, i);
				if (!(i & 0x3fff))
					cond_resched();
			}
		if (mode == 2) {
			/* out of L1 and L2: read and write 512 KiB of other
			 * memory */
			u32 j, x = 0;

			for (j = 0; j < ARRAY_SIZE(flush_buf); j += 8) {
				x += flush_buf[j];
				flush_buf[j] = x;
			}
			cond_resched();
		}
		for (i = 0; i < n; i += st) {
			u32 f = r[i], e = value(gen, i);

			if (!(i & 0x3fff))
				cond_resched();
			if (f == e)
				continue;
			wrong++;
			/* the kind of error, taken at the first word of a block of 16 bytes */
			if (!(i & 3) || st > 1) {
				events++;
				note((base + i * 4) >> 12,
				      f == value(gen, i + 128));
				if (f == value(gen, i + 128))
					shifted++;	/* data of +0x200 */
				else if (gen > 1 && f == value(gen - 1, i))
					stale++;		/* the pass before */
				else
					other++;
				if (reported < 8) {
					reported++;
					pr_info("ramtop-test: pass %lu phys %08lx found %08x expected %08x (%s)\n",
						passes, base + i * 4, f, e,
						f == value(gen, i + 128) ? "data of +0x200" :
						(gen > 1 && f == value(gen - 1, i)) ? "the pass before" :
						"another value");
				}
			}
			if (mode == 3)
				u[i] = e;	/* read-only test: count a damage once */
		}
		if (mode != 3)
			gen++;
		passes++;
	}
	if (sink == 0x12345678)
		pr_info("ramtop-test: (sink)\n");
	pr_info("ramtop-test: END base %08lx size %lx mode %d: %lu passes, %lu wrong words, %lu blocks (of +0x200: %lu, the pass before: %lu, other: %lu)\n",
		base, size, mode, passes, wrong, events, shifted, stale, other);
	for (i = 0; i < map_n; i++)
		pr_info("ramtop-test: PAGE %05x: %u blocks, %u of them of +0x200\n",
			map[i].pfn, map[i].n, map[i].shifted);
	if (map_full)
		pr_info("ramtop-test: map full, %u blocks on further pages\n",
			map_full);
	return -EAGAIN;
}
module_init(ramtop_init);

MODULE_AUTHOR("Marc Torlo <github@torlo.de>");
MODULE_DESCRIPTION("Memory test on a reserved region of RAM (written for the top of the RAM of the Vigor166)");
MODULE_LICENSE("GPL");
