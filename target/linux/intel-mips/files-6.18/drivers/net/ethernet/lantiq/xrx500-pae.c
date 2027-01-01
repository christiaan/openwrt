// SPDX-License-Identifier: GPL-2.0-only
/*
 * Packet accelerator of the Lantiq/Intel xRX500: hardware flow offloading on
 * the second switch macro (GSWIP-R), for boards where that macro has no
 * socket of its own.
 *
 * While offloading is in use, everything the first switch sends to the
 * processor goes through the second switch first:
 *
 *   socket -> GSWIP-L -> DMA2RX channel 1 -> (copy) -> DMA1TX channel 1 -> GSWIP-R
 *     session known: port 2-6 -> DMA1RX channel 5 -> buffer manager -> GSWIP-L -> socket
 *     anything else: port 0   -> DMA1RX channel 0 -> this driver -> DSA, as before
 *
 * Nothing of this is touched until the first flow table asks for hardware
 * offloading. The module can not be unloaded, as the hardware may hold addresses
 * of its memory from then on.
 */
#include <linux/clk.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/etherdevice.h>
#include <linux/if_vlan.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/rhashtable.h>
#include <linux/rtnetlink.h>
#include <linux/seq_file.h>
#include <linux/unaligned.h>
#include <linux/vmalloc.h>
#include <net/dsa.h>
#include <net/flow_offload.h>
#include <net/pkt_cls.h>

#include "lantiq_gswip.h"
#include "lantiq_pce_xrx500.h"
#include "lantiq_dmax.h"

#define GSWR_BASE		0x1a000000
#define GSWL_BASE		0x1c000000
#define QIDT_BASE		0x1e720000
#define DMA1TX_BASE		0x1a100000

/* DMA channel registers; they show the channel selected in DMA_CS. */
#define DMA_CS			0x18
#define DMA_CCTRL		0x1c
#define  CCTRL_ON		BIT(0)
#define  CCTRL_RST		BIT(1)
#define  CCTRL_DIR_TX		BIT(8)
#define  CCTRL_P2PCPY		BIT(24)
#define DMA_CDBA		0x20
#define DMA_CDLEN		0x24
#define DMA_CGBL		0x30
#define DMA_CDPTNR		0x34

#define CTL_OWN			BIT(31)
#define CTL_C			BIT(30)
#define CTL_SOP			BIT(29)
#define CTL_EOP			BIT(28)
#define CTL_BOFF		GENMASK(25, 23)
#define CTL_LEN			GENMASK(15, 0)

/* Registers of the switch that the DSA driver does not name. */
#define BAS			BIT(15)
#define GCTRL			0xF00
#define PCE_VAL(i)		((i) < 5 ? 0x44D - (i) : 0x43C - (i))
#define PCE_RTBL_CTRL		0x46D
#define  RTBL_VLD		BIT(12)
#define  RTBL_READ		(0 << 5)
#define  RTBL_WRITE		(1 << 5)
#define  RTBL_NEXT		(2 << 5)
#define PCE_TFCR_NUM		0x46F
#define PCE_EVLANCFG(p)		(0x541 + 0x10 * (p))
#define PMAC_CTRL_0		0xD03
#define PMAC_CTRL_2		0xD05
#define PMAC_CTRL_4		0xD07
#define PMAC_VAL(i)		(0xD44 - (i))
#define PMAC_ADDR		0xD45
#define PMAC_CTRL		0xD46

#define PMAC_INGRESS		1
#define PMAC_EGRESS		2

/* Tables of the packet classifier and of the routing engine. */
#define PCE_RULE		0x0f
#define PCE_FLAGS		0x18
#define PCE_EGVLAN		0x1e
#define RT_SESSION		0
#define RT_IP			1
#define RT_MAC			2
#define RT_MTU			6

#define SESSIONS		4096
#define CHAIN_MAX		15
#define IPS			2048
#define MACS			512
#define SRC_MACS		64	/* source addresses only have 8 bits */
#define EXT_TCP			0
#define EXT_UDP			100

#define ACT_SNAT		BIT(0)
#define ACT_ROUTE		(1 << 2)
#define ACT_NAPT		(3 << 2)
#define ACT_TTL			BIT(12)

#define PORTS			7	/* sockets are ports 2 to 6 */
#define VLANS			16	/* treatments per port, 0 is untagged */

#define QIDT_MPE1		BIT(8)
#define QIDT_NONE		0xff

#define PMAC_LEN		8
#define NRX			256
#define NCOPY			256
#define BUFSZ			2048
#define RXSZ			ALIGN(PMAC_LEN + VLAN_ETH_FRAME_LEN + 2 * VLAN_HLEN + ETH_FCS_LEN + 7, 8)

struct pae_desc {
	u32 dw1, dw0, ctl, addr;
};

struct pae_ref {
	u32 refs;
	u8 key[8];
};

/* A flow table of Linux that is bound to this driver. */
struct pae_block {
	struct list_head flows;
	bool dead;
};

struct pae_flow {
	struct rhash_head node;
	struct list_head list;
	unsigned long cookie;
	u16 hash, row;
	u16 key[16], val[16];
	u32 packets;		/* as last seen in the table */
	unsigned long used;
};

struct pae {
	void __iomem *l, *r, *qidt, *tx;
	struct device *dev;
	struct net_device *conduit;
	struct net_device_ops ops;
	struct mutex lock;	/* tables of the second switch and all below */

	struct rhashtable flows;
	struct pae_flow *rows[SESSIONS];
	u16 next[SESSIONS];
	u16 hint;
	struct pae_ref ip[IPS], mac[MACS];
	u16 vid[PORTS][VLANS];
	u32 users;
	bool steering;

	u32 added, removed, refused, orphans, collisions, moved, now, most;

	struct napi_struct napi;
	struct pae_desc *rx, *cp;
	dma_addr_t rx_dma, cp_dma;
	void *rxb[NRX];
	dma_addr_t rxb_dma[NRX];
	void *cpb;
	dma_addr_t cpb_dma;
	unsigned int rxn;
	u32 rxch, cpch;
	u64 missed, bad, nomem;
	bool started, failed;
};

static struct pae *pae;

#define LOG(f, ...) pr_info("xrx500-pae: " f, ##__VA_ARGS__)

/* Registers */

static u16 rd(void __iomem *sw, u32 r) { return ioread32(sw + r * 4); }
static void wr(void __iomem *sw, u32 r, u16 v) { iowrite32(v, sw + r * 4); }

static void set(void __iomem *sw, u32 r, u16 v)
{
	wr(sw, r, rd(sw, r) | v);
}

static void clr(void __iomem *sw, u32 r, u16 v)
{
	wr(sw, r, rd(sw, r) & ~v);
}

static int idle(void __iomem *sw, u32 r, u16 bit)
{
	int i;

	for (i = 0; i < 20000; i++) {
		if (!(rd(sw, r) & bit))
			return 0;
		udelay(1);
	}
	LOG("register %03x: bit %04x stays set\n", r, bit);
	return -ETIMEDOUT;
}

static int pmac_write(void __iomem *sw, u16 table, u16 addr, const u16 *v)
{
	int i;

	if (idle(sw, PMAC_CTRL, BAS))
		return -ETIMEDOUT;
	wr(sw, PMAC_ADDR, addr);
	for (i = 0; i < 5; i++)
		wr(sw, PMAC_VAL(i), v[i]);
	wr(sw, PMAC_CTRL, BAS | BIT(5) | table);
	return idle(sw, PMAC_CTRL, BAS);
}

static int pmac_read(void __iomem *sw, u16 table, u16 addr, u16 *v)
{
	int i;

	if (idle(sw, PMAC_CTRL, BAS))
		return -ETIMEDOUT;
	wr(sw, PMAC_ADDR, addr);
	wr(sw, PMAC_CTRL, BAS | table);
	if (idle(sw, PMAC_CTRL, BAS))
		return -ETIMEDOUT;
	for (i = 0; i < 5; i++)
		v[i] = rd(sw, PMAC_VAL(i));
	return 0;
}

static int pce_write(u16 table, u16 addr, const u16 *key, const u16 *val, u16 form)
{
	void __iomem *sw = pae->r;
	int i;

	if (idle(sw, GSWIP_PCE_TBL_CTRL, BAS))
		return -ETIMEDOUT;
	wr(sw, GSWIP_PCE_TBL_ADDR, addr);
	for (i = 0; i < 16; i++)
		wr(sw, GSWIP_PCE_TBL_KEY(i), key[i]);
	wr(sw, GSWIP_PCE_TBL_MASK, 0);
	for (i = 0; i < 16; i++)
		wr(sw, PCE_VAL(i), val[i]);
	wr(sw, GSWIP_PCE_TBL_CTRL, BAS | GSWIP_PCE_TBL_CTRL_VLD | form |
	   GSWIP_PCE_TBL_CTRL_OPMOD_ADWR | table);
	i = idle(sw, GSWIP_PCE_TBL_CTRL, BAS);
	wr(sw, GSWIP_PCE_TBL_CTRL, 0);
	return i;
}

/* The routing tables, through their own control register. Row, key and value
 * are only used by the operation that needs them.
 */
static int rt_write(u16 op, u16 table, u16 addr, const u16 *key, const u16 *val)
{
	void __iomem *sw = pae->r;
	int i;

	if (idle(sw, PCE_RTBL_CTRL, BAS))
		return -ETIMEDOUT;
	wr(sw, GSWIP_PCE_TBL_ADDR, addr);
	for (i = 0; i < 16; i++)
		wr(sw, GSWIP_PCE_TBL_KEY(i), key[i]);
	for (i = 0; i < 16; i++)
		wr(sw, PCE_VAL(i), val[i]);
	wr(sw, PCE_RTBL_CTRL, op | table);
	wr(sw, PCE_RTBL_CTRL, BAS | op | table);
	i = idle(sw, PCE_RTBL_CTRL, BAS);
	wr(sw, GSWIP_PCE_TBL_CTRL, 0);
	return i;
}

/* Number of packets a session has carried. */
static int session_packets(u16 row, u32 *packets)
{
	void __iomem *sw = pae->r;

	if (idle(sw, PCE_RTBL_CTRL, BAS))
		return -ETIMEDOUT;
	wr(sw, GSWIP_PCE_TBL_ADDR, row);
	wr(sw, PCE_RTBL_CTRL, RTBL_READ | RT_SESSION);
	wr(sw, PCE_RTBL_CTRL, BAS | RTBL_READ | RT_SESSION);
	if (idle(sw, PCE_RTBL_CTRL, BAS))
		return -ETIMEDOUT;
	*packets = (u32)rd(sw, PCE_VAL(11)) << 16 | rd(sw, PCE_VAL(10));
	wr(sw, GSWIP_PCE_TBL_CTRL, 0);
	return 0;
}

/* Setup of the second switch */

/* Value and mask of 16 parser flags; the table stores them per four bits as
 * the set of values that match.
 */
static int flags_write(u16 row, u16 want, u16 care)
{
	u16 key[16] = {}, val[16] = {};
	int i, n;

	for (i = 0; i < 4; i++)
		for (n = 0; n < 16; n++)
			if (!((n ^ (want >> i * 4)) & (care >> i * 4) & 0xf))
				key[i] |= BIT(n);
	return pce_write(PCE_FLAGS, row, key, val, GSWIP_PCE_TBL_CTRL_KEYFORM);
}

/* Look up packets with these parser flags in the session table. Everything
 * that Linux has to see is left out: fragments, IP options, tunnels, a TTL
 * that runs out, and TCP packets that open or end a connection.
 */
static int rule_write(u16 row, u16 proto, u16 lsb, u16 lsb_care, u8 ext)
{
	/* The marks for "any", as in the switch driver; key 0: any port. */
	u16 key[16] = { 0x7f1f, 0x3f3f, 0x7f7f, 0x7f7f, 0x7f7f, 0x7f7f, 0x7f0f,
			0x1f1f, 0x7f1f, 0x7f3f, 0x7f7f, 0x7f7f,
			(2 * row) << 8 | (2 * row + 1), 0x7f7f, 0x001f };
	u16 val[16] = { [3] = 0x7f1f, [6] = 6, [8] = 3, [9] = ext << 8 | 3 };
	int err;

	err = flags_write(2 * row, proto, 0x0400 | 0x0100 | 0x0080 | proto |
			  0x0008 | 0x0004 | 0x0002);
	if (!err)
		err = flags_write(2 * row + 1, lsb, lsb_care | 0x0008 | 0x0004);
	if (!err)
		err = pce_write(PCE_RULE, row + 1, key, val, 0);
	return err;
}

static u8 vlan_base(int port)
{
	return port ? (port - 1) * 16 : 236;
}

/* Treatment of the tags of outgoing packets, per sub-interface of the port.
 * Port 0 leaves them alone, the others remove them and may add one.
 */
static int vlan_write(int port, int sub, u16 vid)
{
	u16 key[16] = {}, val[16] = { BIT(0) };

	if (port) {
		val[0] |= BIT(2);
		val[1] = BIT(2);
		if (vid)
			val[1] |= BIT(3) | vid << 4;
	}
	return pce_write(PCE_EGVLAN, vlan_base(port) + sub, key, val, 0);
}

static int switch_init(void)
{
	void __iomem *sw = pae->r;
	u16 key[16] = {}, val[16] = { 1501 }, v[5];
	int i, n, err;

	wr(sw, GSWIP_SWRES, BIT(0));
	usleep_range(5000, 10000);
	wr(sw, GSWIP_SWRES, 0);
	usleep_range(1000, 2000);

	for (i = 0; i < 16; i++) {
		clr(sw, GSWIP_FDMA_PCTRLp(i), GSWIP_FDMA_PCTRL_EN);
		clr(sw, GSWIP_SDMA_PCTRLp(i), GSWIP_SDMA_PCTRL_EN);
	}
	set(sw, GCTRL, BIT(15));

	wr(sw, GSWIP_PCE_TBL_CTRL, GSWIP_PCE_TBL_CTRL_OPMOD_ADWR);
	wr(sw, GSWIP_PCE_TBL_MASK, 0);
	for (i = 0; i < ARRAY_SIZE(gswip_xrx500_pce_microcode); i++) {
		wr(sw, GSWIP_PCE_TBL_ADDR, i);
		wr(sw, PCE_VAL(0), gswip_xrx500_pce_microcode[i].val_0);
		wr(sw, PCE_VAL(1), gswip_xrx500_pce_microcode[i].val_1);
		wr(sw, PCE_VAL(2), gswip_xrx500_pce_microcode[i].val_2);
		wr(sw, PCE_VAL(3), gswip_xrx500_pce_microcode[i].val_3);
		set(sw, GSWIP_PCE_TBL_CTRL, BAS);
		err = idle(sw, GSWIP_PCE_TBL_CTRL, BAS);
		if (err)
			return err;
	}
	set(sw, GSWIP_PCE_GCTRL_0, GSWIP_PCE_GCTRL_0_MC_VALID);
	wr(sw, GSWIP_PCE_TBL_CTRL, 0);

	/* What no rule or session handles goes to port 0. */
	wr(sw, GSWIP_PCE_PMAP1, 1);
	wr(sw, GSWIP_PCE_PMAP2, 1);
	wr(sw, GSWIP_PCE_PMAP3, 1);
	set(sw, GSWIP_PCE_GCTRL_0, GSWIP_PCE_GCTRL_0_MTFL);
	err = idle(sw, GSWIP_PCE_GCTRL_0, GSWIP_PCE_GCTRL_0_MTFL);
	if (err)
		return err;

	clr(sw, GSWIP_BM_QUEUE_GCTRL, GENMASK(11, 10));
	clr(sw, PMAC_CTRL_4, BIT(0));
	clr(sw, PMAC_CTRL_2, GENMASK(1, 0));
	set(sw, PMAC_CTRL_2, BIT(3));
	set(sw, PMAC_CTRL_0, BIT(8));
	wr(sw, PCE_TFCR_NUM, 128);

	/* Incoming channel i: header in the packet, no fixed destination. */
	for (i = 0; i < 16; i++) {
		memset(v, 0, sizeof(v));
		v[1] = i << 12;
		v[3] = 0xffff;
		v[4] = i < 4 ? 0xd1 : 0x81;
		err = pmac_write(sw, PMAC_INGRESS, i, v);
		if (err)
			return err;
	}
	/* Sockets leave through channel 5, the rest through channel 0. */
	for (i = 0; i < 16; i++)
		for (n = 0; n < 64; n++) {
			memset(v, 0, sizeof(v));
			v[1] = i >= 2 && i < PORTS ? 5 : 0;
			v[2] = 1;
			err = pmac_write(sw, PMAC_EGRESS,
					 i | (n & 15) << 4 | (n >> 4) << 8, v);
			if (err)
				return err;
		}

	for (i = 0; i < 16; i++)
		for (n = 0; n < (i ? 16 : 18) && vlan_base(i) + n < 256; n++) {
			if (i > 14)	/* overlaps port 0, not in use */
				break;
			err = vlan_write(i, n, 0);
			if (err)
				return err;
		}
	for (i = 0; i < 16; i++)
		wr(sw, PCE_EVLANCFG(i), BAS | (i < 15 ? vlan_base(i) : 0));
	set(sw, GSWIP_PCE_GCTRL_0, GSWIP_PCE_GCTRL_0_VLAN);

	err = rule_write(0, 0x0010, 0, 0, EXT_TCP);
	if (!err)
		err = rule_write(1, 0x0020, 0x8000, 0x8000, EXT_UDP);
	if (!err)
		err = rt_write(RTBL_WRITE, RT_MTU, 1, key, val);
	memset(val, 0, sizeof(val));
	for (i = 0; i < SESSIONS && !err; i++) {
		key[5] = i;
		err = rt_write(RTBL_WRITE, RT_SESSION, i, key, val);
		pae->next[i] = i;
	}
	if (err)
		return err;

	for (i = 0; i < 16; i++) {
		if (i < 15)
			set(sw, GSWIP_PCE_PCTRL_0p(i), GSWIP_PCE_PCTRL_0_INGRESS);
		set(sw, GSWIP_PCE_PCTRL_3p(i), GSWIP_PCE_PCTRL_3_LNDIS);
		set(sw, GSWIP_FDMA_PCTRLp(i), GSWIP_FDMA_PCTRL_EN);
		set(sw, GSWIP_SDMA_PCTRLp(i), GSWIP_SDMA_PCTRL_EN);
		wr(sw, GSWIP_BM_PCFGp(i), GSWIP_BM_PCFG_CNTEN);
	}
	return 0;
}

/* Way back to the sockets: translated packets have entries of their own in
 * the queue table, and the first switch has to follow the port map that is
 * in front of the packet.
 */
static int way_back(void)
{
	u16 v[5];
	u32 i, x, shift;
	int p, err;

	for (i = 0; i < 0x4000; i++) {
		p = i >> 4 & 0xf;
		if (!(i & QIDT_MPE1) || p < 2 || p >= PORTS)
			continue;
		shift = (i & 3) * 8;
		x = __raw_readl(pae->qidt + (i & ~3));
		if ((x >> shift & 0xff) != QIDT_NONE)
			return -EBUSY;
		__raw_writel((x & ~(0xff << shift)) | (15 + p) << shift,
			     pae->qidt + (i & ~3));
	}
	wmb();
	for (p = 2; p < PORTS; p++) {
		err = pmac_read(pae->l, PMAC_INGRESS, p, v);
		if (err)
			return err;
		if ((v[1] & 0x80) != 0x80 || !(v[4] & 1))
			return -EBUSY;
		v[4] |= BIT(4);
		err = pmac_write(pae->l, PMAC_INGRESS, p, v);
		if (err)
			return err;
	}
	return 0;
}

/* Send what the first switch has for the processor to channel 1, which is
 * copied into the second switch, or to channel 0 as without this driver.
 */
static int steer(bool on)
{
	u16 v[5];
	int i, err;

	for (i = 0; i < 64; i++) {
		u16 row = (i & 15) << 4 | (i >> 4) << 8;

		err = pmac_read(pae->l, PMAC_EGRESS, row, v);
		if (err)
			return err;
		v[1] = (v[1] & ~0xf) | on;
		err = pmac_write(pae->l, PMAC_EGRESS, row, v);
		if (err)
			return err;
	}
	pae->steering = on;
	LOG("traffic goes %s\n", on ? "through the accelerator" : "to the processor");
	return 0;
}

/* Receive: what the second switch has no session for */

static void rx_arm(int i)
{
	struct pae_desc *d = &pae->rx[i];

	WRITE_ONCE(d->addr, pae->rxb_dma[i]);
	wmb();	/* address before ownership */
	WRITE_ONCE(d->ctl, CTL_OWN | CTL_SOP | CTL_EOP | RXSZ);
	wmb();	/* ownership before the next descriptor is touched */
}

static void rx_one(int i, u32 ctl)
{
	u32 len = FIELD_GET(CTL_LEN, ctl), off = FIELD_GET(CTL_BOFF, ctl);
	struct net_device *dev = pae->conduit;
	struct sk_buff *skb;

	if (len < PMAC_LEN + ETH_HLEN || off + len > RXSZ ||
	    !(ctl & CTL_SOP) || !(ctl & CTL_EOP)) {
		pae->bad++;
		return;
	}
	dma_sync_single_for_cpu(pae->dev, pae->rxb_dma[i], off + len,
				DMA_FROM_DEVICE);
	skb = napi_alloc_skb(&pae->napi, len);
	if (!skb) {
		pae->nomem++;
		return;
	}
	/* The header still names the socket, so DSA takes it from here. */
	skb_put_data(skb, pae->rxb[i] + off, len);
	dev_sw_netstats_rx_add(dev, len - PMAC_LEN);
	skb->protocol = eth_type_trans(skb, dev);
	pae->missed++;
	napi_gro_receive(&pae->napi, skb);
}

static int rx_poll(struct napi_struct *napi, int budget)
{
	int done = 0;

	while (done < budget) {
		int i = pae->rxn;
		u32 ctl = READ_ONCE(pae->rx[i].ctl);

		if ((ctl & CTL_OWN) || !(ctl & CTL_C))
			break;
		rmb();	/* ownership before the packet */
		rx_one(i, ctl);
		dma_sync_single_for_device(pae->dev, pae->rxb_dma[i], RXSZ,
					   DMA_FROM_DEVICE);
		rx_arm(i);
		pae->rxn = (i + 1) % NRX;
		done++;
	}
	if (done < budget && napi_complete_done(napi, done))
		ltq_dma_chan_irq_enable(pae->rxch);
	return done;
}

static int rx_intr(u32 chan, void *data, int flags)
{
	napi_schedule(&pae->napi);
	return 0;
}

static int rx_start(void)
{
	int i, err;

	pae->rx = dma_alloc_coherent(pae->dev, NRX * sizeof(*pae->rx),
				     &pae->rx_dma, GFP_KERNEL);
	if (!pae->rx)
		return -ENOMEM;
	for (i = 0; i < NRX; i++) {
		pae->rxb[i] = kmalloc(RXSZ, GFP_KERNEL);
		if (!pae->rxb[i])
			return -ENOMEM;
		pae->rxb_dma[i] = dma_map_single(pae->dev, pae->rxb[i], RXSZ,
						 DMA_FROM_DEVICE);
		if (dma_mapping_error(pae->dev, pae->rxb_dma[i]))
			return -ENOMEM;
		rx_arm(i);
	}
	netif_napi_add(pae->conduit, &pae->napi, rx_poll);
	napi_enable(&pae->napi);

	err = ltq_dma_chan_reset(pae->rxch);
	if (err)
		return err;
	ltq_dma_chan_desc_free(pae->rxch);
	err = ltq_dma_chan_desc_cfg(pae->rxch, pae->rx_dma, NRX);
	if (!err)
		err = ltq_dma_chan_pseudo_irq_handler_callback_cfg(pae->rxch, rx_intr, pae);
	if (!err)
		err = ltq_dma_chan_on(pae->rxch);
	if (!err)
		err = ltq_dma_chan_irq_enable(pae->rxch);
	return err;
}

/* Copy from the first to the second switch: two channels on one ring */

static int tx_wait(u32 bit)
{
	int i;

	for (i = 0; i < 10000; i++) {
		if (!(ioread32(pae->tx + DMA_CCTRL) & bit))
			return 0;
		udelay(1);
	}
	return -ETIMEDOUT;
}

static int copy_start(void)
{
	void __iomem *tx = pae->tx;
	int i, err;

	pae->cp = dma_alloc_coherent(pae->dev, NCOPY * sizeof(*pae->cp),
				     &pae->cp_dma, GFP_KERNEL);
	pae->cpb = dma_alloc_coherent(pae->dev, NCOPY * BUFSZ, &pae->cpb_dma,
				      GFP_KERNEL);
	if (!pae->cp || !pae->cpb)
		return -ENOMEM;
	for (i = 0; i < NCOPY; i++) {
		pae->cp[i].addr = pae->cpb_dma + i * BUFSZ;
		wmb();	/* address before ownership */
		pae->cp[i].ctl = CTL_OWN | CTL_SOP | CTL_EOP | (BUFSZ - 64);
	}
	wmb();	/* the ring before the channels */

	err = ltq_request_dma(pae->cpch, "xrx500-pae");
	if (!err)
		err = ltq_dma_chan_reset(pae->cpch);
	if (!err)
		err = ltq_dma_chan_desc_cfg(pae->cpch, pae->cp_dma, NCOPY);
	if (err)
		return err;

	iowrite32(1, tx + DMA_CS);
	iowrite32(ioread32(tx + DMA_CCTRL) | CCTRL_RST, tx + DMA_CCTRL);
	err = tx_wait(CCTRL_RST);
	if (err)
		return err;
	iowrite32(BUFSZ - 64, tx + DMA_CGBL);
	iowrite32(pae->cp_dma, tx + DMA_CDBA);
	iowrite32(NCOPY, tx + DMA_CDLEN);
	iowrite32(ioread32(tx + DMA_CCTRL) | CCTRL_DIR_TX | CCTRL_P2PCPY,
		  tx + DMA_CCTRL);
	iowrite32(ioread32(tx + DMA_CCTRL) | CCTRL_ON, tx + DMA_CCTRL);
	iowrite32(0, tx + DMA_CS);
	return ltq_dma_chan_on(pae->cpch);
}

/* Addresses that sessions share */

static int ref_get(struct pae_ref *t, int from, int to, const void *key, int len,
		   bool *fresh)
{
	int i, free = -ENOSPC;

	*fresh = false;
	for (i = from; i < to; i++) {
		if (!t[i].refs) {
			if (free < 0)
				free = i;
		} else if (!memcmp(t[i].key, key, len)) {
			t[i].refs++;
			return i;
		}
	}
	if (free >= 0) {
		memcpy(t[free].key, key, len);
		t[free].refs = 1;
		*fresh = true;
	}
	return free;
}

static int ip_get(__be32 a)
{
	u16 key[16] = {}, val[16] = { ntohl(a) & 0xffff, ntohl(a) >> 16 };
	bool fresh;
	int i = ref_get(pae->ip, 1, IPS, &a, 4, &fresh);

	if (i >= 0 && fresh && rt_write(RTBL_WRITE, RT_IP, i, key, val)) {
		pae->ip[i].refs = 0;
		return -EIO;
	}
	return i;
}

static int mac_get(const u8 *m, bool source)
{
	u16 key[16] = {}, val[16] = { m[4] << 8 | m[5], m[2] << 8 | m[3],
				      m[0] << 8 | m[1] };
	bool fresh;
	int i = ref_get(pae->mac, source ? 1 : SRC_MACS,
			source ? SRC_MACS : MACS, m, ETH_ALEN, &fresh);

	if (i >= 0 && fresh && rt_write(RTBL_WRITE, RT_MAC, i, key, val)) {
		pae->mac[i].refs = 0;
		return -EIO;
	}
	return i;
}

static void session_put(struct pae_flow *f)
{
	if (f->key[0])
		pae->ip[f->key[0]].refs--;
	if (f->key[1])
		pae->ip[f->key[1]].refs--;
	if (f->val[2])
		pae->ip[f->val[2]].refs--;
	if (f->val[4] >> 8)
		pae->mac[f->val[4] >> 8].refs--;
	if (f->val[5])
		pae->mac[f->val[5]].refs--;
}

/* The number of the treatment that adds this tag on this port. */
static int vlan_get(int port, u16 vid)
{
	int i, err;

	if (!vid)
		return 0;
	for (i = 1; i < VLANS; i++) {
		if (pae->vid[port][i] == vid)
			return i;
		if (!pae->vid[port][i])
			break;
	}
	if (i == VLANS)
		return -ENOSPC;
	err = vlan_write(port, i, vid);
	if (err)
		return err;
	pae->vid[port][i] = vid;
	return i;
}

/* Sessions. A session is looked up by a hash of 12 bits, which is a row. Rows
 * with the same hash form a chain that starts in the row of the hash. A row
 * whose own hash is in use never holds a session of another chain.
 */

static u16 session_hash(__be32 s, __be32 d, u16 sp, u16 dp, u8 ext)
{
	u8 b[13];
	u32 crc = 0;
	int i, j;

	memcpy(b, &s, 4);
	memcpy(b + 4, &d, 4);
	put_unaligned_be16(sp, b + 8);
	put_unaligned_be16(dp, b + 10);
	b[12] = ext;
	for (i = 0; i < sizeof(b); i++) {
		crc ^= b[i] << 8;
		for (j = 0; j < 8; j++)
			crc = (crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1) & 0xffff;
	}
	return crc & (SESSIONS - 1);
}

static int row_clear(u16 row)
{
	u16 none[16] = { [5] = row };

	pae->rows[row] = NULL;
	pae->next[row] = row;
	return rt_write(RTBL_WRITE, RT_SESSION, row, none, none);
}

static int row_write(struct pae_flow *f, u16 row, u16 next)
{
	f->key[5] = next;
	f->row = row;
	pae->rows[row] = f;
	pae->next[row] = next;
	return rt_write(RTBL_VLD | RTBL_WRITE, RT_SESSION, row, f->key, f->val);
}

static int row_link(u16 row, u16 next)
{
	struct pae_flow *f = pae->rows[row];

	f->key[5] = next;
	pae->next[row] = next;
	return rt_write(RTBL_VLD | RTBL_NEXT, RT_SESSION, row, f->key, f->val);
}

static u16 row_before(struct pae_flow *f)
{
	u16 r = f->hash;

	while (pae->next[r] != f->row)
		r = pae->next[r];
	return r;
}

static int row_free(void)
{
	int i;

	for (i = 0; i < SESSIONS; i++) {
		pae->hint = (pae->hint + 1) % SESSIONS;
		if (!pae->rows[pae->hint])
			return pae->hint;
	}
	return -ENOSPC;
}

/* Keep the count over a move; packets in between are not counted. */
static void row_count(struct pae_flow *f)
{
	u32 n;

	if (!session_packets(f->row, &n)) {
		f->val[10] = n;
		f->val[11] = n >> 16;
	}
}

static int session_add(struct pae_flow *f)
{
	struct pae_flow *old = pae->rows[f->hash];
	int row, depth = 1, err;
	u16 r;

	if (!old)
		return row_write(f, f->hash, f->hash);

	row = row_free();
	if (row < 0)
		return row;
	if (old->hash != f->hash) {
		u16 before = row_before(old);

		row_count(old);
		err = row_write(old, row, pae->next[f->hash] == f->hash ?
				row : pae->next[f->hash]);
		if (!err)
			err = row_link(before, row);
		if (!err)
			err = row_write(f, f->hash, f->hash);
		pae->moved++;
		return err;
	}
	for (r = f->hash; pae->next[r] != r; r = pae->next[r])
		if (++depth >= CHAIN_MAX)
			return -ENOSPC;
	pae->collisions++;
	err = row_write(f, row, row);
	return err ?: row_link(r, row);
}

static int session_del(struct pae_flow *f)
{
	u16 row = f->row, next = pae->next[row], before;
	struct pae_flow *n;
	int err;

	if (row != f->hash) {
		before = row_before(f);
		err = row_link(before, next == row ? before : next);
		return row_clear(row) ?: err;
	}
	if (next == row)
		return row_clear(row);

	/* The first of the chain goes: the second takes its row. */
	n = pae->rows[next];
	row_count(n);
	err = row_write(n, row, pae->next[next] == next ? row : pae->next[next]);
	return row_clear(next) ?: err;
}

/* Flow offloading */

static const struct rhashtable_params flow_params = {
	.head_offset = offsetof(struct pae_flow, node),
	.key_offset = offsetof(struct pae_flow, cookie),
	.key_len = sizeof(unsigned long),
	.automatic_shrinking = true,
};

struct pae_data {
	__be32 saddr, daddr, new_saddr, new_daddr;
	u16 sport, dport, new_sport, new_dport;
	u8 mac[2 * ETH_ALEN];
	u16 vid;
};

static int parse_mangle(const struct flow_action_entry *a, struct pae_data *d)
{
	u32 val = ntohl((__force __be32)a->mangle.val);
	u16 half;

	switch (a->mangle.htype) {
	case FLOW_ACT_MANGLE_HDR_TYPE_ETH:
		if (a->mangle.offset > 8)
			return -EINVAL;
		/* The core shifts half a word as a number, so take it back
		 * the same way: this works on both byte orders.
		 */
		if (!a->mangle.mask) {
			memcpy(d->mac + a->mangle.offset, &a->mangle.val, 4);
		} else if (a->mangle.mask == 0xffff) {
			half = a->mangle.val >> 16;
			memcpy(d->mac + a->mangle.offset + 2, &half, 2);
		} else {
			half = a->mangle.val;
			memcpy(d->mac + a->mangle.offset, &half, 2);
		}
		return 0;
	case FLOW_ACT_MANGLE_HDR_TYPE_IP4:
		if (a->mangle.offset == offsetof(struct iphdr, saddr))
			memcpy(&d->new_saddr, &a->mangle.val, 4);
		else if (a->mangle.offset == offsetof(struct iphdr, daddr))
			memcpy(&d->new_daddr, &a->mangle.val, 4);
		else
			return -EINVAL;
		return 0;
	case FLOW_ACT_MANGLE_HDR_TYPE_TCP:
	case FLOW_ACT_MANGLE_HDR_TYPE_UDP:
		if (a->mangle.offset == 0 && a->mangle.mask == ~htonl(0xffff))
			d->new_dport = val;
		else if (a->mangle.offset == 0)
			d->new_sport = val >> 16;
		else if (a->mangle.offset == 2)
			d->new_dport = val;
		else
			return -EINVAL;
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

static int flow_add(struct pae_block *b, struct flow_cls_offload *cls)
{
	struct flow_rule *rule = flow_cls_offload_flow_rule(cls);
	struct net_device *odev = NULL;
	struct flow_match_control control;
	struct flow_match_ipv4_addrs addrs;
	struct flow_match_basic basic;
	struct flow_match_ports ports;
	struct flow_action_entry *a;
	struct pae_data d = {};
	struct dsa_port *dp;
	struct pae_flow *f;
	bool snat, dnat;
	int i, sub, err;
	u8 ext;

	if (b->dead)
		return -EOPNOTSUPP;
	if (rhashtable_lookup_fast(&pae->flows, &cls->cookie, flow_params))
		return -EEXIST;
	if (!flow_rule_match_key(rule, FLOW_DISSECTOR_KEY_CONTROL) ||
	    !flow_rule_match_key(rule, FLOW_DISSECTOR_KEY_BASIC) ||
	    !flow_rule_match_key(rule, FLOW_DISSECTOR_KEY_PORTS))
		return -EOPNOTSUPP;
	flow_rule_match_control(rule, &control);
	if (control.key->addr_type != FLOW_DISSECTOR_KEY_IPV4_ADDRS)
		return -EOPNOTSUPP;
	flow_rule_match_basic(rule, &basic);
	if (basic.key->ip_proto == IPPROTO_TCP)
		ext = EXT_TCP;
	else if (basic.key->ip_proto == IPPROTO_UDP)
		ext = EXT_UDP;
	else
		return -EOPNOTSUPP;
	flow_rule_match_ports(rule, &ports);
	flow_rule_match_ipv4_addrs(rule, &addrs);
	d.saddr = d.new_saddr = addrs.key->src;
	d.daddr = d.new_daddr = addrs.key->dst;
	d.sport = d.new_sport = ntohs(ports.key->src);
	d.dport = d.new_dport = ntohs(ports.key->dst);

	flow_action_for_each(i, a, &rule->action) {
		switch (a->id) {
		case FLOW_ACTION_MANGLE:
			err = parse_mangle(a, &d);
			if (err)
				return err;
			break;
		case FLOW_ACTION_REDIRECT:
			odev = a->dev;
			break;
		case FLOW_ACTION_CSUM:
		case FLOW_ACTION_VLAN_POP:
			break;
		case FLOW_ACTION_VLAN_PUSH:
			if (d.vid || a->vlan.proto != htons(ETH_P_8021Q) ||
			    !a->vlan.vid)
				return -EOPNOTSUPP;
			d.vid = a->vlan.vid;
			break;
		default:
			return -EOPNOTSUPP;
		}
	}
	if (!odev || !is_valid_ether_addr(d.mac) ||
	    !is_valid_ether_addr(d.mac + ETH_ALEN))
		return -EINVAL;
	dp = dsa_port_from_netdev(odev);
	if (IS_ERR(dp) || dsa_port_to_conduit(dp) != pae->conduit ||
	    dp->index < 2 || dp->index >= PORTS || odev->mtu != ETH_DATA_LEN)
		return -EOPNOTSUPP;
	snat = d.new_saddr != d.saddr || d.new_sport != d.sport;
	dnat = d.new_daddr != d.daddr || d.new_dport != d.dport;
	if (snat && dnat)	/* the table has room for one address */
		return -EOPNOTSUPP;
	sub = vlan_get(dp->index, d.vid);
	if (sub < 0)
		return sub;

	f = kzalloc(sizeof(*f), GFP_KERNEL);
	if (!f)
		return -ENOMEM;
	f->cookie = cls->cookie;
	f->used = jiffies;
	f->hash = session_hash(d.saddr, d.daddr, d.sport, d.dport, ext);
	f->key[2] = d.dport;
	f->key[3] = d.sport;
	f->key[4] = BAS | ext;
	f->val[0] = BIT(dp->index);
	f->val[1] = sub << 11;		/* bits 11:8 of the sub-interface */
	f->val[7] = 0x3f << 8;		/* no RTP counter */
	f->val[12] = ACT_TTL | ACT_ROUTE;

	err = ip_get(d.daddr);
	if (err >= 0) {
		f->key[0] = err;
		err = ip_get(d.saddr);
	}
	if (err >= 0) {
		f->key[1] = err;
		err = mac_get(d.mac + ETH_ALEN, true);
	}
	if (err >= 0) {
		f->val[4] = err << 8 | 1;
		err = mac_get(d.mac, false);
	}
	if (err >= 0) {
		f->val[5] = err;
		if (snat || dnat) {
			f->val[3] = snat ? d.new_sport : d.new_dport;
			f->val[12] = ACT_TTL | ACT_NAPT | (snat ? ACT_SNAT : 0);
			err = ip_get(snat ? d.new_saddr : d.new_daddr);
			if (err >= 0)
				f->val[2] = err;
		}
	}
	if (err >= 0)
		err = session_add(f);
	if (err < 0)
		goto put;
	err = rhashtable_insert_fast(&pae->flows, &f->node, flow_params);
	if (err) {
		session_del(f);
		goto put;
	}
	list_add_tail(&f->list, &b->flows);
	pae->added++;
	pae->now++;
	pae->most = max(pae->most, pae->now);
	return 0;
put:
	session_put(f);
	kfree(f);
	return err;
}

static void flow_drop(struct pae_flow *f)
{
	session_del(f);
	session_put(f);
	rhashtable_remove_fast(&pae->flows, &f->node, flow_params);
	list_del(&f->list);
	kfree(f);
	pae->removed++;
	pae->now--;
}

static int flow_del(struct flow_cls_offload *cls)
{
	struct pae_flow *f;

	f = rhashtable_lookup_fast(&pae->flows, &cls->cookie, flow_params);
	if (!f)
		return -ENOENT;
	flow_drop(f);
	return 0;
}

static int flow_stats(struct flow_cls_offload *cls)
{
	struct pae_flow *f;
	u32 n;
	int err;

	f = rhashtable_lookup_fast(&pae->flows, &cls->cookie, flow_params);
	if (!f)
		return -ENOENT;
	err = session_packets(f->row, &n);
	if (err)
		return err;
	if (n != f->packets) {
		/* The switch only counts packets, not bytes. */
		cls->stats.pkts += (u32)(n - f->packets);
		f->packets = n;
		f->used = jiffies;
	}
	cls->stats.lastused = f->used;
	return 0;
}

static int flow_cmd(enum tc_setup_type type, void *type_data, void *cb_priv)
{
	struct flow_cls_offload *cls = type_data;
	struct pae_block *b = cb_priv;
	int err;

	if (type != TC_SETUP_CLSFLOWER)
		return -EOPNOTSUPP;
	mutex_lock(&pae->lock);
	switch (cls->command) {
	case FLOW_CLS_REPLACE:
		err = flow_add(b, cls);
		if (err)
			pae->refused++;
		break;
	case FLOW_CLS_DESTROY:
		err = flow_del(cls);
		break;
	case FLOW_CLS_STATS:
		err = flow_stats(cls);
		break;
	default:
		err = -EOPNOTSUPP;
	}
	mutex_unlock(&pae->lock);
	return err;
}

static LIST_HEAD(block_list);

/* When a flow table goes away, Linux first unbinds the driver and only then
 * drops the flows, so it never asks to remove them. A session that stays would
 * keep forwarding a connection that no longer passes the firewall.
 */
static void block_flush(struct pae_block *b)
{
	struct pae_flow *f, *tmp;

	mutex_lock(&pae->lock);
	b->dead = true;
	list_for_each_entry_safe(f, tmp, &b->flows, list) {
		flow_drop(f);
		pae->orphans++;
	}
	mutex_unlock(&pae->lock);
}

static void block_release(void *cb_priv)
{
	block_flush(cb_priv);
	kfree(cb_priv);
}

static void users_add(int n)
{
	mutex_lock(&pae->lock);
	pae->users += n;
	if (pae->steering != !!pae->users)
		steer(pae->users);
	mutex_unlock(&pae->lock);
}

static int hw_start(void)
{
	struct device_node *np;
	struct clk *freq, *gate;
	int err;

	np = of_find_compatible_node(NULL, NULL, "lantiq,xrx500-gswip-r");
	if (!np)
		return -ENODEV;
	freq = of_clk_get_by_name(np, "freq");
	gate = of_clk_get_by_name(np, "gate");
	of_node_put(np);
	if (IS_ERR(freq) || IS_ERR(gate))
		return -ENODEV;
	err = clk_prepare_enable(freq);
	if (!err)
		err = clk_prepare_enable(gate);
	if (err)
		return err;
	msleep(20);
	if ((rd(pae->r, GSWIP_VERSION) & 0xfff) != 0x030)
		return -ENODEV;

	err = switch_init();
	if (!err)
		err = rx_start();
	if (!err)
		err = copy_start();
	if (!err)
		err = way_back();
	return err;
}

/* The first flow table starts the hardware. It is not tried again after a failure. */
static int hw_get(void)
{
	int err;

	mutex_lock(&pae->lock);
	if (!pae->started && !pae->failed) {
		err = hw_start();
		pae->started = !err;
		pae->failed = err;
		LOG("start: %d\n", err);
	}
	err = pae->started ? 0 : -EOPNOTSUPP;
	mutex_unlock(&pae->lock);
	return err;
}

static int setup_tc(struct net_device *dev, enum tc_setup_type type, void *type_data)
{
	struct flow_block_offload *f = type_data;
	struct flow_block_cb *cb;
	struct pae_block *b;
	int err;

	if (type != TC_SETUP_FT)
		return -EOPNOTSUPP;
	if (f->binder_type != FLOW_BLOCK_BINDER_TYPE_CLSACT_INGRESS)
		return -EOPNOTSUPP;
	f->driver_block_list = &block_list;

	switch (f->command) {
	case FLOW_BLOCK_BIND:
		cb = flow_block_cb_lookup(f->block, flow_cmd, dev);
		if (cb) {
			flow_block_cb_incref(cb);
			return 0;
		}
		err = hw_get();
		if (err)
			return err;
		b = kzalloc(sizeof(*b), GFP_KERNEL);
		if (!b)
			return -ENOMEM;
		INIT_LIST_HEAD(&b->flows);
		cb = flow_block_cb_alloc(flow_cmd, dev, b, block_release);
		if (IS_ERR(cb)) {
			kfree(b);
			return PTR_ERR(cb);
		}
		flow_block_cb_incref(cb);
		flow_block_cb_add(cb, f);
		list_add_tail(&cb->driver_list, &block_list);
		users_add(1);
		return 0;
	case FLOW_BLOCK_UNBIND:
		cb = flow_block_cb_lookup(f->block, flow_cmd, dev);
		if (!cb)
			return -ENOENT;
		if (!flow_block_cb_decref(cb)) {
			block_flush(flow_block_cb_priv(cb));
			flow_block_cb_remove(cb, f);
			list_del(&cb->driver_list);
			users_add(-1);
		}
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

/* State, in debugfs */

static int status_show(struct seq_file *s, void *unused)
{
	int i, ips = 0, macs = 0, wrong = 0;

	mutex_lock(&pae->lock);
	if (!pae->started) {
		seq_puts(s, pae->failed ? "failed\n" : "not in use\n");
		mutex_unlock(&pae->lock);
		return 0;
	}
	for (i = 0; i < IPS; i++)
		ips += !!pae->ip[i].refs;
	for (i = 0; i < MACS; i++)
		macs += !!pae->mac[i].refs;
	for (i = 0; i < SESSIONS; i++) {
		struct pae_flow *f = pae->rows[i];

		if (!f) {
			wrong += pae->next[i] != i;
			continue;
		}
		wrong += f->row != i;
		wrong += pae->rows[f->hash] == NULL ||
			 pae->rows[f->hash]->hash != f->hash;
	}
	seq_printf(s, "steering %d users %u\n", pae->steering, pae->users);
	seq_printf(s, "sessions now %u most %u added %u removed %u refused %u orphans %u\n",
		   pae->now, pae->most, pae->added, pae->removed, pae->refused,
		   pae->orphans);
	seq_printf(s, "collisions %u moved %u wrong rows %d addresses %d macs %d\n",
		   pae->collisions, pae->moved, wrong, ips, macs);
	seq_printf(s, "to linux %llu bad %llu no memory %llu\n", pae->missed,
		   pae->bad, pae->nomem);
	mutex_unlock(&pae->lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(status);

static int sessions_show(struct seq_file *s, void *unused)
{
	u32 n;
	int i;

	mutex_lock(&pae->lock);
	for (i = 0; i < SESSIONS; i++) {
		struct pae_flow *f = pae->rows[i];

		if (!f)
			continue;
		if (session_packets(i, &n))
			break;
		seq_printf(s, "row %d hash %u next %u %s %pI4:%u > %pI4:%u port map %x new %pI4:%u flags %x sub %u packets %u\n",
			   i, f->hash, pae->next[i],
			   f->key[4] & 0xff ? "udp" : "tcp",
			   pae->ip[f->key[1]].key, f->key[3],
			   pae->ip[f->key[0]].key, f->key[2], f->val[0],
			   pae->ip[f->val[2]].key, f->val[3], f->val[12],
			   f->val[1] >> 11, n);
	}
	mutex_unlock(&pae->lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(sessions);

static int __init pae_init(void)
{
	struct device_node *np;
	struct dentry *dir;
	bool free;
	int err;

	/* Where the second switch has sockets, its own driver uses it. */
	np = of_find_compatible_node(NULL, NULL, "lantiq,xrx500-gswip-r");
	free = np && !of_device_is_available(np);
	of_node_put(np);
	if (!free)
		return -ENODEV;
	pae = vzalloc(sizeof(*pae));
	if (!pae)
		return -ENOMEM;
	mutex_init(&pae->lock);
	pae->rxch = _DMA_C(DMA1RX, DMA1RX_PORT, 0);
	pae->cpch = _DMA_C(DMA2RX, DMA2RX_PORT, 1);
	pae->l = ioremap(GSWL_BASE, 0x4000);
	pae->r = ioremap(GSWR_BASE, 0x4000);
	pae->qidt = ioremap(QIDT_BASE, 0x4000);
	pae->tx = ioremap(DMA1TX_BASE, 0x100);
	pae->conduit = dev_get_by_name(&init_net, "cbm0");
	if (!pae->l || !pae->r || !pae->qidt || !pae->tx || !pae->conduit) {
		err = -ENODEV;
		goto err_put;
	}
	pae->dev = pae->conduit->dev.parent;
	err = rhashtable_init(&pae->flows, &flow_params);
	if (err)
		goto err_put;

	dir = debugfs_create_dir("xrx500-pae", NULL);
	debugfs_create_file("status", 0400, dir, NULL, &status_fops);
	debugfs_create_file("sessions", 0400, dir, NULL, &sessions_fops);

	rtnl_lock();
	pae->ops = *pae->conduit->netdev_ops;
	pae->ops.ndo_setup_tc = setup_tc;
	WRITE_ONCE(pae->conduit->netdev_ops, &pae->ops);
	rtnl_unlock();
	return 0;

err_put:
	if (pae->conduit)
		dev_put(pae->conduit);
	for (int i = 0; i < 4; i++) {
		void __iomem *m[] = { pae->l, pae->r, pae->qidt, pae->tx };

		if (m[i])
			iounmap(m[i]);
	}
	vfree(pae);
	return err;
}

module_init(pae_init);
MODULE_DESCRIPTION("Packet accelerator of the xRX500");
MODULE_LICENSE("GPL");
