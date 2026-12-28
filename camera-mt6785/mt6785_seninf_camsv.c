// SPDX-License-Identifier: GPL-2.0-only
/*
 * Safe-probe Phase 1 skeleton driver for MT6785 SENINF + MIPI RX ANA + CAMSV1
 * on Xiaomi Redmi Note 8 Pro (xiaomi-begonia, mainline 6.16.4).
 *
 * Strictly based on docs/CAMERA-BRINGUP-PHASE1.md:
 *   - seninf_top / seninf1..5 : 0x1a040000 (size 0x0a000)
 *   - mipi_rx_ana_csi0a..2b   : 0x11c80000 (size 0x0c000)
 *   - camsv1 (CAMSV0/1)       : 0x1a050000 (size 0x01000, IRQ GIC_SPI 279)
 *   - target sensor           : ov8856 @ i2c7 0x10 (chip ID 0x00885a @ 0x300a)
 *   - power domain            : MT6785_POWER_DOMAIN_CAM (1)
 *
 * Safe default: enable_hw=0. Loading/probing with enable_hw=0 NEVER touches
 * MMIO registers, clocks, or power domains.
 */

#include <linux/clk.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/types.h>

#define MT6785_SENINF_BASE_PHYS		0x1a040000UL
#define MT6785_SENINF_SIZE		0x0000a000UL

#define MT6785_MIPI_RX_ANA_BASE_PHYS	0x11c80000UL
#define MT6785_MIPI_RX_ANA_SIZE		0x0000c000UL

#define MT6785_CAMSV1_BASE_PHYS		0x1a050000UL
#define MT6785_CAMSV1_SIZE		0x00001000UL
#define MT6785_CAMSV1_IRQ_SPI		279

/*
 * Preliminary diagnostic read offsets (base/status windows) used solely when
 * enable_hw=1 for register sanity checks. Verify exact bitfields against
 * downstream seninf_cfg.h / camera_isp.c before writing any control bits.
 */
#define SENINF_TOP_CTRL_OFFSET		0x0000
#define SENINF_TOP_CMODEL_PAR_OFFSET	0x0004
#define SENINF_TOP_MUX_CTRL_OFFSET	0x0008
#define SENINF_VERSION_OFFSET		0x000c

#define MIPI_RX_ANA_CSI0A_OFFSET	0x0000
#define MIPI_RX_ANA_CSI0A_STAT_OFFSET	0x0004
#define MIPI_RX_ANA_CSI1A_OFFSET	0x1000
#define MIPI_RX_ANA_CSI2A_OFFSET	0x2000

#define CAMSV_MODULE_EN_OFFSET		0x0010
#define CAMSV_FMT_SEL_OFFSET		0x0014
#define CAMSV_INT_EN_OFFSET		0x0018
#define CAMSV_INT_STATUS_OFFSET		0x001c

static bool enable_hw;
module_param(enable_hw, bool, 0444);
MODULE_PARM_DESC(enable_hw,
		 "Enable MMIO mapping and status register dump (default: 0 = safe probe)");

enum mt6785_cam_role {
	MT6785_CAM_ROLE_SENINF = 0,
	MT6785_CAM_ROLE_CAMSV,
};

struct mt6785_seninf_camsv {
	struct device *dev;
	enum mt6785_cam_role role;

	void __iomem *seninf_base;
	void __iomem *mipi_rx_base;
	void __iomem *camsv1_base;

	int irq;
	bool pm_enabled;
};

static int mt6785_cam_map_and_dump(struct mt6785_seninf_camsv *priv)
{
	struct device *dev = priv->dev;

	/*
	 * Map the three Phase 1 MMIO windows directly using the verified
	 * MT6785 physical addresses from docs/CAMERA-BRINGUP-PHASE1.md.
	 *
	 * WARNING: Only load with enable_hw=1 after MT6785_POWER_DOMAIN_CAM
	 * and required camsys/topckgen clocks are active on real hardware,
	 * otherwise reading unclocked APB/AXI ranges can trigger an SError.
	 */
	priv->seninf_base = devm_ioremap(dev, MT6785_SENINF_BASE_PHYS,
					 MT6785_SENINF_SIZE);
	if (!priv->seninf_base) {
		dev_err(dev, "failed to ioremap seninf @ 0x%lx\n",
			MT6785_SENINF_BASE_PHYS);
		return -ENOMEM;
	}

	priv->mipi_rx_base = devm_ioremap(dev, MT6785_MIPI_RX_ANA_BASE_PHYS,
					  MT6785_MIPI_RX_ANA_SIZE);
	if (!priv->mipi_rx_base) {
		dev_err(dev, "failed to ioremap mipi_rx_ana @ 0x%lx\n",
			MT6785_MIPI_RX_ANA_BASE_PHYS);
		return -ENOMEM;
	}

	priv->camsv1_base = devm_ioremap(dev, MT6785_CAMSV1_BASE_PHYS,
					 MT6785_CAMSV1_SIZE);
	if (!priv->camsv1_base) {
		dev_err(dev, "failed to ioremap camsv1 @ 0x%lx\n",
			MT6785_CAMSV1_BASE_PHYS);
		return -ENOMEM;
	}

	dev_info(dev, "mapped seninf=0x%lx(+0x%lx) mipi_rx=0x%lx(+0x%lx) camsv1=0x%lx(+0x%lx)\n",
		 MT6785_SENINF_BASE_PHYS, MT6785_SENINF_SIZE,
		 MT6785_MIPI_RX_ANA_BASE_PHYS, MT6785_MIPI_RX_ANA_SIZE,
		 MT6785_CAMSV1_BASE_PHYS, MT6785_CAMSV1_SIZE);

	dev_info(dev, "seninf regs: [+0x00]=0x%08x [+0x04]=0x%08x [+0x08]=0x%08x [+0x0c]=0x%08x\n",
		 readl(priv->seninf_base + SENINF_TOP_CTRL_OFFSET),
		 readl(priv->seninf_base + SENINF_TOP_CMODEL_PAR_OFFSET),
		 readl(priv->seninf_base + SENINF_TOP_MUX_CTRL_OFFSET),
		 readl(priv->seninf_base + SENINF_VERSION_OFFSET));

	dev_info(dev, "mipi_rx_ana regs: csi0a[+0x00]=0x%08x csi0a[+0x04]=0x%08x csi1a[+0x1000]=0x%08x csi2a[+0x2000]=0x%08x\n",
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET),
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_STAT_OFFSET),
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI1A_OFFSET),
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI2A_OFFSET));

	dev_info(dev, "camsv1 regs: en[+0x10]=0x%08x fmt[+0x14]=0x%08x int_en[+0x18]=0x%08x int_st[+0x1c]=0x%08x\n",
		 readl(priv->camsv1_base + CAMSV_MODULE_EN_OFFSET),
		 readl(priv->camsv1_base + CAMSV_FMT_SEL_OFFSET),
		 readl(priv->camsv1_base + CAMSV_INT_EN_OFFSET),
		 readl(priv->camsv1_base + CAMSV_INT_STATUS_OFFSET));

	return 0;
}

static int mt6785_seninf_camsv_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mt6785_seninf_camsv *priv;
	const void *match_data;
	int ret;

	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->dev = dev;
	match_data = of_device_get_match_data(dev);
	if (match_data)
		priv->role = (enum mt6785_cam_role)(uintptr_t)match_data;
	priv->irq = -ENXIO;

	platform_set_drvdata(pdev, priv);

	dev_info(dev, "probe role=%s enable_hw=%d (Phase 1 safe-probe skeleton)\n",
		 priv->role == MT6785_CAM_ROLE_CAMSV ? "camsv" : "seninf",
		 enable_hw);

	if (!enable_hw) {
		dev_info(dev, "safe mode active: skipping MMIO, clocks, and power domains\n");
		return 0;
	}

	/*
	 * TODO (Phase 1b — Power/Clocks):
	 *   - Enable MT6785_POWER_DOMAIN_CAM via pm_runtime_enable/get_sync.
	 *   - Acquire and enable clocks from DT:
	 *       seninf: cam_seninf, top_seninf0, top_seninf1, top_seninf2
	 *       camsv1: cam_main, cam_tg, camsv (CLK_CAM_SV0)
	 *   - Validate GPIO 94 (cam_mipi_switch_sel) routing for ov8856.
	 *
	 * TODO (Phase 1b — SENINF / MIPI RX ANA):
	 *   - Register v4l2_subdev with sink pad (CSI-2) and source pad (CAMSV).
	 *   - Program mipi_rx_ana_csi* (termination, lane swap, settle time)
	 *     for ov8856 @ i2c7 0x10 (2 or 4 D-PHY lanes, 720/360 MHz link freq).
	 *   - Enable SENINF_CTRL and route SENINF_MUX -> CAMSV1 on s_stream(1).
	 *
	 * TODO (Phase 1b — CAMSV1 / V4L2 Video Device):
	 *   - Register media_device, v4l2_device, v4l2_async_notifier for
	 *     ov8856 ("ovti,ov8856", i2c7 @ 0x10, chip ID 0x00885a @ 0x300a).
	 *   - Register /dev/video0 (V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING)
	 *     backed by videobuf2 DMA-contig (vb2_dma_contig) + IOMMU larb6
	 *     (M4U_PORT_CAM_IMGO).
	 *   - Program CAMSV_TG_SEN_MODE, CAMSV_TG_SEN_GRAB_PXL/LIN,
	 *     CAMSV_IMGO_BASE_ADDR, CAMSV_IMGO_STRIDE, CAMSV_IMGO_XSIZE/YSIZE.
	 *   - Request IRQ GIC_SPI 279 (frame done) and complete buffers via
	 *     vb2_buffer_done() (RAW10 / SBGGR10 or SGRBG10).
	 */

	priv->irq = platform_get_irq_optional(pdev, 0);
	if (priv->irq > 0)
		dev_info(dev, "DT IRQ=%d (expected CAMSV1 GIC_SPI %d)\n",
			 priv->irq, MT6785_CAMSV1_IRQ_SPI);

	ret = mt6785_cam_map_and_dump(priv);
	if (ret)
		return ret;

	return 0;
}

static void mt6785_seninf_camsv_remove(struct platform_device *pdev)
{
	struct mt6785_seninf_camsv *priv = platform_get_drvdata(pdev);

	if (priv && priv->pm_enabled) {
		pm_runtime_put_sync(&pdev->dev);
		pm_runtime_disable(&pdev->dev);
	}

	dev_info(&pdev->dev, "removed MT6785 camera Phase 1 skeleton\n");
}

static const struct of_device_id mt6785_seninf_camsv_of_match[] = {
	{
		.compatible = "mediatek,mt6785-seninf",
		.data = (const void *)(uintptr_t)MT6785_CAM_ROLE_SENINF,
	},
	{
		.compatible = "mediatek,mt6785-camsv",
		.data = (const void *)(uintptr_t)MT6785_CAM_ROLE_CAMSV,
	},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, mt6785_seninf_camsv_of_match);

static struct platform_driver mt6785_seninf_camsv_driver = {
	.probe = mt6785_seninf_camsv_probe,
	.remove = mt6785_seninf_camsv_remove,
	.driver = {
		.name = "mt6785-seninf-camsv",
		.of_match_table = mt6785_seninf_camsv_of_match,
	},
};

module_platform_driver(mt6785_seninf_camsv_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("begonia-pmos-wifi");
MODULE_DESCRIPTION("MT6785 Camera Phase 1 safe-probe skeleton (SENINF + MIPI RX + CAMSV1)");
