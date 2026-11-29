/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * NXP i.MX95 vendor quirk for the Synopsys DWC3 UDC driver (udc_dwc3.c,
 * PR #127454 style: struct dwc3_vendor_quirks with PHY hooks).
 *
 * Register layout from the i.MX 95 Reference Manual (Rev. 7):
 *   - USB3 controller     : 0x4C100000 (HSIO USB_3_01 USB3)
 *   - USB3 GLUE registers : 0x4C1F0000 (PHY_CTRL0..6, PHY_STATUS0, ...)
 *   - USB3 PHY TCA        : 0x4C1FC000
 *   - HSIOMIX BLK_CTRL    : 0x4C010000 (GPR_REG0: USB_PHY_REF_CLK_SEL)
 *
 * This header is included from udc_dwc3.h, after the definitions of
 * struct udc_dwc3_config and struct dwc3_vendor_quirks.
 *
 * All SoC specific setup is done in the phy_init hook, which the core driver
 * calls before the controller soft reset: the soft reset only completes when
 * the PHY clocks are running.
 *
 * The clocks of the controller are not enabled here: when booting from U-Boot
 * they are already running, and the SM does not let this agent gate them.
 * Leave "clocks" out of the devicetree node.
 */

#ifndef ZEPHYR_DRIVERS_USB_UDC_DWC3_NXP_IMX95_H
#define ZEPHYR_DRIVERS_USB_UDC_DWC3_NXP_IMX95_H

#include <zephyr/kernel.h>
#include <zephyr/sys/device_mmio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/sys_io.h>
#include <zephyr/sys/util.h>

/* HSIOMIX BLK_CTRL (0x4C010000) */
#define IMX95_BLKCTL_GPR_REG0                 0x00
/* 0: 24 MHz XTAL, 1: 100 MHz HSIO PLL */
#define IMX95_BLKCTL_GPR_REG0_USB_PHY_REF_SEL BIT(6)

/* USB3 GLUE (0x4C1F0000) */
#define IMX95_GLUE_PHY_CTRL0        0x40
#define IMX95_PHY_CTRL0_REF_USE_PAD BIT(0)
#define IMX95_PHY_CTRL0_REF_CLKDIV2 BIT(1)
#define IMX95_PHY_CTRL0_REF_SSP_EN  BIT(2)
/* RM: reserved, set to 0b10 */
#define IMX95_PHY_CTRL0_REFCLKSEL_MASK GENMASK(4, 3)
#define IMX95_PHY_CTRL0_FSEL_MASK      GENMASK(10, 5)
#define IMX95_PHY_CTRL0_FSEL_100MHZ    0x27
#define IMX95_PHY_CTRL0_FSEL_24MHZ     0x2A
#define IMX95_PHY_CTRL0_SSC_EN         BIT(11)

#define IMX95_GLUE_PHY_CTRL1             0x44
#define IMX95_PHY_CTRL1_PHY_RESET        BIT(0)
/* Battery charging detect/source circuits, reset value 1 */
#define IMX95_PHY_CTRL1_VDATSRCENB0      BIT(19)
#define IMX95_PHY_CTRL1_VDATDETENB0      BIT(20)
#define IMX95_PHY_CTRL1_SYS_VBUSVALID_SW BIT(28)
#define IMX95_PHY_CTRL1_USB_DEV_POR      BIT(29)

#define IMX95_GLUE_PHY_CTRL2                   0x48
#define IMX95_PHY_CTRL2_SYS_VBUSVALID_SEL_MASK GENMASK(22, 21)
/* Use PHY_CTRL1[28] */
#define IMX95_PHY_CTRL2_SYS_VBUSVALID_SEL_SW   3

#define IMX95_GLUE_PHY_CTRL6                0x58
#define IMX95_PHY_CTRL6_ALT_CLK_SEL         BIT(0)
#define IMX95_PHY_CTRL6_ALT_CLK_EN          BIT(1)
/* 0: pipe3 RxTermination inactive */
#define IMX95_PHY_CTRL6_RXTERM_OVERRIDE     BIT(28)
/* 1: pipe3 RxTermination from the register */
#define IMX95_PHY_CTRL6_RXTERM_OVERRIDE_SEL BIT(29)

#define IMX95_GLUE_PHY_STATUS0                0x80
#define IMX95_PHY_STATUS0_PIPE_CLK_VALID      BIT(30)
#define IMX95_PHY_STATUS0_UTMI_CLK_VALID      BIT(31)

/* USB3 PHY TCA (0x4C1FC000) */
#define IMX95_TCA_GCFG                  0x10
#define IMX95_TCA_SYSMODE_CFG           0x18
#define IMX95_TCA_SYSMODE_TYPEC_FLIP    BIT(2)
#define IMX95_TCA_SYSMODE_TYPEC_DISABLE BIT(3)

/* Time to wait for the PHY clocks after the PHY reset is released */
#define IMX95_PHY_CLK_TIMEOUT_US 10000

/*
 * Per instance state. It is written when the register blocks are mapped on
 * the first phy_init call, so it lives in RAM although the core driver keeps
 * a const pointer to it.
 */
struct dwc3_imx95 {
	uintptr_t blkctl_phys;
	uintptr_t glue_phys;
	uintptr_t tca_phys;
	size_t blkctl_size;
	size_t glue_size;
	size_t tca_size;
	mm_reg_t blkctl;
	mm_reg_t glue;
	mm_reg_t tca;
	bool force_vbus_valid;
	bool typec_flipped;
	bool mapped;
};

static inline void imx95_rmw(mm_reg_t addr, uint32_t clr, uint32_t set)
{
	uint32_t v = sys_read32(addr);

	v &= ~clr;
	v |= set;
	sys_write32(v, addr);
}

static bool imx95_phy_clocks_valid(mm_reg_t glue)
{
	const uint32_t want = IMX95_PHY_STATUS0_UTMI_CLK_VALID | IMX95_PHY_STATUS0_PIPE_CLK_VALID;

	for (uint32_t t = 0; t < IMX95_PHY_CLK_TIMEOUT_US; t += 10) {
		if ((sys_read32(glue + IMX95_GLUE_PHY_STATUS0) & want) == want) {
			return true;
		}

		k_busy_wait(10);
	}

	return false;
}

static int dwc3_imx95_phy_init(const struct device *dev)
{
	/* The core driver holds a const pointer, the state is ours to change */
	struct dwc3_imx95 *q = (struct dwc3_imx95 *)DEV_CFG(dev)->quirk_data;
	mm_reg_t blkctl;
	mm_reg_t glue;
	mm_reg_t tca;
	uint32_t fsel;

	/* phy_init runs on every controller initialization, map only once */
	if (!q->mapped) {
		device_map(&q->blkctl, q->blkctl_phys, q->blkctl_size, K_MEM_CACHE_NONE);
		device_map(&q->glue, q->glue_phys, q->glue_size, K_MEM_CACHE_NONE);
		device_map(&q->tca, q->tca_phys, q->tca_size, K_MEM_CACHE_NONE);
		q->mapped = true;
	}

	blkctl = q->blkctl;
	glue = q->glue;
	tca = q->tca;

	/*
	 * The reference clock selected in GPR_REG0 must match PHY_CTRL0.FSEL.
	 * The reset value of GPR_REG0.USB_PHY_REF_CLK_SEL is 24 MHz, but the
	 * reset value of PHY_CTRL0.FSEL is 100 MHz, so align them explicitly.
	 */
	fsel = (sys_read32(blkctl + IMX95_BLKCTL_GPR_REG0) & IMX95_BLKCTL_GPR_REG0_USB_PHY_REF_SEL)
		       ? IMX95_PHY_CTRL0_FSEL_100MHZ
		       : IMX95_PHY_CTRL0_FSEL_24MHZ;

	/*
	 * Hold the PHY in reset while it is configured, and disable the battery
	 * charging detect/source circuits.
	 */
	imx95_rmw(glue + IMX95_GLUE_PHY_CTRL1,
		  IMX95_PHY_CTRL1_VDATSRCENB0 | IMX95_PHY_CTRL1_VDATDETENB0,
		  IMX95_PHY_CTRL1_PHY_RESET);

	/* REF_SSP_EN stays low until the reference clock is configured */
	imx95_rmw(glue + IMX95_GLUE_PHY_CTRL0,
		  IMX95_PHY_CTRL0_FSEL_MASK | IMX95_PHY_CTRL0_REFCLKSEL_MASK |
			  IMX95_PHY_CTRL0_REF_USE_PAD | IMX95_PHY_CTRL0_REF_CLKDIV2 |
			  IMX95_PHY_CTRL0_REF_SSP_EN,
		  FIELD_PREP(IMX95_PHY_CTRL0_FSEL_MASK, fsel) |
			  FIELD_PREP(IMX95_PHY_CTRL0_REFCLKSEL_MASK, 0x2) |
			  IMX95_PHY_CTRL0_SSC_EN);

	/*
	 * PHY_CTRL6 = 0x20000000: ALT_CLK_SEL and ALT_CLK_EN cleared, and the
	 * pipe3 RxTermination taken from the register (inactive). Without it the
	 * PIPE clock is not valid and the first endpoint commands (DEPCFG,
	 * DEPXFERCFG) time out.
	 */
	imx95_rmw(glue + IMX95_GLUE_PHY_CTRL6,
		  IMX95_PHY_CTRL6_ALT_CLK_SEL | IMX95_PHY_CTRL6_ALT_CLK_EN |
			  IMX95_PHY_CTRL6_RXTERM_OVERRIDE,
		  IMX95_PHY_CTRL6_RXTERM_OVERRIDE_SEL);

	/* Device mode: power-on reset as a USB device */
	imx95_rmw(glue + IMX95_GLUE_PHY_CTRL1, 0, IMX95_PHY_CTRL1_USB_DEV_POR);

	/* Enable the reference clock to the SS prescaler, then release the reset */
	imx95_rmw(glue + IMX95_GLUE_PHY_CTRL0, 0, IMX95_PHY_CTRL0_REF_SSP_EN);
	k_busy_wait(100);
	imx95_rmw(glue + IMX95_GLUE_PHY_CTRL1, IMX95_PHY_CTRL1_PHY_RESET, 0);

	/*
	 * Type-C assist in system configuration mode (OP_MODE = 0), where
	 * TCA_SYSMODE_CFG controls the mux directly. The reset value is the
	 * "controller synced" mode, which waits for handshakes from the
	 * controller.
	 */
	sys_write32(0, tca + IMX95_TCA_GCFG);
	imx95_rmw(tca + IMX95_TCA_SYSMODE_CFG,
		  IMX95_TCA_SYSMODE_TYPEC_DISABLE | IMX95_TCA_SYSMODE_TYPEC_FLIP,
		  q->typec_flipped ? IMX95_TCA_SYSMODE_TYPEC_FLIP : 0);

	/* Bring-up aid: treat VBUS as always valid, the D+ pull-up is then always on */
	if (q->force_vbus_valid) {
		imx95_rmw(glue + IMX95_GLUE_PHY_CTRL2, IMX95_PHY_CTRL2_SYS_VBUSVALID_SEL_MASK,
			  FIELD_PREP(IMX95_PHY_CTRL2_SYS_VBUSVALID_SEL_MASK,
				     IMX95_PHY_CTRL2_SYS_VBUSVALID_SEL_SW));
		imx95_rmw(glue + IMX95_GLUE_PHY_CTRL1, 0, IMX95_PHY_CTRL1_SYS_VBUSVALID_SW);
	}

	/*
	 * The soft reset that follows needs the PHY clocks. Not fatal for now:
	 * a warning shows if they did not come up.
	 * TODO: return -ETIMEDOUT once PHY_STATUS0 is confirmed on hardware.
	 */
	if (!imx95_phy_clocks_valid(glue)) {
		printk("imx95-usb: PHY clocks not valid, PHY_STATUS0=0x%08x\n",
		       sys_read32(glue + IMX95_GLUE_PHY_STATUS0));
	}

	return 0;
}

static const struct dwc3_vendor_quirks dwc3_imx95_quirks = {
	.phy_init = dwc3_imx95_phy_init,
};

#define DWC3_IMX95_DEFINE_NODE(n)                                                                  \
	static struct dwc3_imx95 dwc3_imx95_##n = {                                                \
		.blkctl_phys = DT_INST_REG_ADDR_BY_NAME(n, blkctl),                                \
		.blkctl_size = DT_INST_REG_SIZE_BY_NAME(n, blkctl),                                \
		.glue_phys = DT_INST_REG_ADDR_BY_NAME(n, glue),                                    \
		.glue_size = DT_INST_REG_SIZE_BY_NAME(n, glue),                                    \
		.tca_phys = DT_INST_REG_ADDR_BY_NAME(n, tca),                                      \
		.tca_size = DT_INST_REG_SIZE_BY_NAME(n, tca),                                      \
		.force_vbus_valid = DT_INST_PROP(n, nxp_force_vbus_valid),                         \
		.typec_flipped = DT_INST_PROP(n, nxp_typec_flipped),                               \
	};

#define DWC3_IMX95_DEFINE(n)                                                                       \
	COND_CODE_1(DT_NODE_HAS_COMPAT(DT_DRV_INST(n), nxp_dwc3_imx95),                            \
		    (DWC3_IMX95_DEFINE_NODE(n)), ())

DT_INST_FOREACH_STATUS_OKAY(DWC3_IMX95_DEFINE)

#endif /* ZEPHYR_DRIVERS_USB_UDC_DWC3_NXP_IMX95_H */
