// SPDX-License-Identifier: GPL-2.0-only
/*
 * Safe-probe Phase 1j driver for MT6785 SENINF + MIPI RX ANA + CAMSV1
 * on Xiaomi Redmi Note 8 Pro (xiaomi-begonia, mainline 6.16.4).
 *
 * Strictly based on docs/CAMERA-BRINGUP-PHASE1.md:
 *   - seninf_top / seninf1..5 : 0x1a040000 (size 0x0a000)
 *   - mipi_rx_ana_csi0a..2b   : 0x11c80000 (size 0x0c000)
 *   - camsv1 (CAMSV0/1)       : 0x1a050000 (size 0x01000, IRQ GIC_SPI 279)
 *   - target sensor           : ov8856 @ i2c7 0x10 (chip ID 0x00885a @ 0x300a)
 *   - power domain            : MT6785_POWER_DOMAIN_CAM (1)
 *
 * Safe defaults:
 *   - enable_hw=0     : NEVER touches MMIO registers, clocks, or power domains.
 *   - register_v4l2=0 : NEVER registers v4l2_device, async notifier, vb2_queue,
 *                       or /dev/video* nodes.
 */

#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/ktime.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/property.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fh.h>
#include <media/v4l2-ioctl.h>
#if IS_ENABLED(CONFIG_V4L2_ASYNC)
#include <media/v4l2-async.h>
#include <media/v4l2-subdev.h>
#endif
#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
#include <media/videobuf2-dma-contig.h>
#include <media/videobuf2-v4l2.h>
#endif

#define MT6785_CAM_DRV_NAME		"mt6785-seninf-camsv"

#define MT6785_SENINF_BASE_PHYS		0x1a040000UL
#define MT6785_SENINF_SIZE		0x0000a000UL

#define MT6785_MIPI_RX_ANA_BASE_PHYS	0x11c80000UL
#define MT6785_MIPI_RX_ANA_SIZE		0x0000c000UL

#define MT6785_CAMSV1_BASE_PHYS		0x1a050000UL
#define MT6785_CAMSV1_SIZE		0x00001000UL
#define MT6785_CAMSV1_IRQ_SPI		279

/*
 * Verified MT6785 SENINF offsets from stock begonia seninf.c
 * (drivers/misc/mediatek/imgsensor/src/common/v1_1/seninf.c, base 0x1a040000):
 *   - SENINF_TOP_MUX_CTRL_0/1 : +0x0010 / +0x0014
 *   - SENINF_CAM_MUX_CTRL1/2  : +0x0404 / +0x0408
 *   - Per-SENINF (i=0..4, +i*0x1000): CTRL=+0x0200, CSI2_CTRL=+0x0210,
 *     CSI2_EN=+0x0a00, CSI2_IRQ_ST=+0x0ac8 (W1C), MUX_CTRL_0=+0x0d00.
 */
#define SENINF_TOP_CTRL_OFFSET		0x0000
#define SENINF_TOP_CMODEL_PAR_OFFSET	0x0004
#define SENINF_TOP_MUX_CTRL_0_OFFSET	0x0010 /* verified: seninf.c */
#define SENINF_TOP_MUX_CTRL_1_OFFSET	0x0014 /* verified: seninf.c */
#define SENINF_CAM_MUX_CTRL1_OFFSET	0x0404 /* verified: seninf.c */
#define SENINF_CAM_MUX_CTRL2_OFFSET	0x0408 /* verified: seninf.c */
#define SENINF_INSTANCE_STRIDE		0x1000 /* verified: seninf.c (i=0..4) */
#define SENINF_MAX_INSTANCES		5
#define SENINF1_CTRL_OFFSET		0x0200 /* verified: seninf.c */
#define SENINF1_CSI2_CTRL_OFFSET	0x0210 /* verified: seninf.c */
#define SENINF1_CSI2_EN_OFFSET		0x0a00 /* verified: seninf.c */
#define SENINF1_CSI2_IRQ_ST_OFFSET	0x0ac8 /* verified: seninf.c (W1C) */
#define SENINF1_MUX_CTRL_0_OFFSET	0x0d00 /* verified: seninf.c */

/*
 * Phase 1j SENINF / CSI2 / MIPI_RX_ANA bitfields:
 *   - Register offsets above are verified against stock begonia seninf.c.
 *   - Bit masks marked with TODO: verify must be confirmed against live
 *     register dumps or MT6785 HAL seninf_drv.cpp before production use.
 */
#define SENINF_CTRL_EN			BIT(0)
#define SENINF_CSI2_CTRL_EN		BIT(0) /* TODO: verify */
#define SENINF_CSI2_CTRL_SW_RST		BIT(1) /* TODO: verify */
#define SENINF_CSI2_EN_LANE0		BIT(0) /* TODO: verify */
#define SENINF_CSI2_EN_LANE1		BIT(1) /* TODO: verify */
#define SENINF_CSI2_EN_LANE2		BIT(2) /* TODO: verify */
#define SENINF_CSI2_EN_LANE3		BIT(3) /* TODO: verify */
#define SENINF_CSI2_EN_2LANE_MASK	(SENINF_CSI2_EN_LANE0 | \
					 SENINF_CSI2_EN_LANE1) /* TODO: verify */
#define SENINF_CSI2_EN_4LANE_MASK	(SENINF_CSI2_EN_LANE0 | \
					 SENINF_CSI2_EN_LANE1 | \
					 SENINF_CSI2_EN_LANE2 | \
					 SENINF_CSI2_EN_LANE3) /* TODO: verify */
#define SENINF_CSI2_IRQ_CLEAR_ALL	0xffffffffU /* W1C */
#define SENINF_MUX_CTRL_0_EN		BIT(0)
#define SENINF_MUX_CTRL_0_SW_RST	BIT(1) /* TODO: verify */
#define SENINF_TOP_MUX_NIBBLE_MASK	0xfU   /* TODO: verify */
#define SENINF_CAM_MUX_NIBBLE_MASK	0xfU   /* TODO: verify */

#define MIPI_RX_ANA_CSI0A_OFFSET	0x0000
#define MIPI_RX_ANA_CSI0A_STAT_OFFSET	0x0004
#define MIPI_RX_ANA_CSI1A_OFFSET	0x1000
#define MIPI_RX_ANA_CSI2A_OFFSET	0x2000
#define MIPI_RX_ANA_BG_CORE_EN		BIT(0) /* TODO: verify */
#define MIPI_RX_ANA_BG_LPF_EN		BIT(1) /* TODO: verify */

/*
 * CAMSV1 register offsets (base 0x1a050000 = CAMSV_0_BASE_HW in MT6785).
 * Audited against xiaomi-begonia-dev/android_kernel_xiaomi_mt6785:
 *   - drivers/misc/mediatek/cameraisp/src/mt6785/inc/cam_regs.h (identical to isp_50)
 *   - drivers/misc/mediatek/cameraisp/src/mt6785/camera_isp.c
 *
 * IMGO DMA layout matches CAM_REG_IMGO_* - 0x1000 (BASE=0x0020, OFST=0x0028,
 * XSIZE=0x0030, YSIZE=0x0034, STRIDE=0x0038). CAMSV_FMT_SEL (+0x0514) is
 * programmed by userspace HAL in stock Android and kept read-only until
 * bitfields are confirmed on live hardware.
 */
#define CAMSV_IMGO_BASE_ADDR		0x0020 /* verified: CAMSV_REG_IMGO_BASE_ADDR */
#define CAMSV_IMGO_OFST_ADDR		0x0028 /* cross-checked: CAM_IMGO - 0x1000 */
#define CAMSV_IMGO_XSIZE		0x0030 /* cross-checked: CAM_REG_IMGO_XSIZE - 0x1000 */
#define CAMSV_IMGO_YSIZE		0x0034 /* cross-checked: CAM_REG_IMGO_YSIZE - 0x1000 */
#define CAMSV_IMGO_STRIDE		0x0038 /* cross-checked: CAM_IMGO + 0x18 */
#define CAMSV_FBC_IMGO_CTL1		0x0110 /* verified: CAMSV_REG_FBC_IMGO_CTL1 */
#define CAMSV_FBC_IMGO_CTL2		0x0114 /* verified: CAMSV_REG_FBC_IMGO_CTL2 */
#define CAMSV_TG_SEN_MODE		0x0230 /* verified: CAMSV_REG_TG_SEN_MODE */
#define CAMSV_VF_CON			0x0234 /* verified: CAMSV_REG_TG_VF_CON */
#define CAMSV_TG_INTER_ST		0x026c /* verified: CAMSV_REG_TG_INTER_ST */
#define CAMSV_TG_TIME_STAMP		0x02a0 /* verified: CAMSV_REG_TG_TIME_STAMP */
#define CAMSV_MODULE_EN			0x0510 /* verified: CAMSV_REG_MODULE_EN */
#define CAMSV_FMT_SEL			0x0514 /* HAL-side; read-only until live verify */
#define CAMSV_INT_EN			0x0518 /* verified: CAMSV_REG_INT_EN */
#define CAMSV_INT_STATUS		0x051c /* verified: CAMSV_REG_INT_STATUS */
#define CAMSV_SW_CTL			0x0520 /* verified: CAMSV_REG_SW_CTL */

/*
 * Verified MT6785 CAMSV bitfields (cam_regs.h / camera_isp.c):
 *   - IMGO DMA enable is BIT(4) in CAMSV_MODULE_EN (no separate CAMSV_DMA_EN reg).
 *   - CAMSV_INT_STATUS is read-to-clear by default (ISP_Irq_CAMSV only calls ISP_RD32).
 *   - CAMSV_SW_CTL reset sequence (camera_isp.c:5152-5166):
 *       write 0x4 -> write 0x0 -> write 0x1 -> poll == 0x3 -> write 0x0.
 */
#define CAMSV_TG_SEN_MODE_CMOS_EN	BIT(0)  /* verified: camera_isp.c:5174 */
#define CAMSV_MODULE_EN_IMGO_EN		BIT(4)  /* verified: camera_isp.c:3598 (0x10) */
#define CAMSV_VF_CON_VFDATA_EN		BIT(0)  /* verified: camera_isp.c:3605 (0x1) */
#define CAMSV_INT_VS1_ST		BIT(0)  /* verified: SV_VS1_ST */
#define CAMSV_INT_SOF_ST		BIT(7)  /* verified: SV_SOF_INT_ST */
#define CAMSV_INT_PASS1_DON_ST		BIT(10) /* verified: SV_HW_PASS1_DON_ST */
#define CAMSV_INT_SW_PASS1_DON_ST	BIT(20) /* verified: SV_SW_PASS1_DON_ST */
#define CAMSV_SW_CTL_SW_RST		BIT(0)  /* verified: camera_isp.c:5154 */
#define CAMSV_SW_CTL_SW_RST_ST		BIT(1)  /* verified: camera_isp.c:5155 */
#define CAMSV_SW_CTL_IMGO_RST_TRIG	BIT(2)  /* verified: camera_isp.c:5152 */
#define CAMSV_SW_CTL_RST_DONE_MASK	(CAMSV_SW_CTL_SW_RST | CAMSV_SW_CTL_SW_RST_ST)

/*
 * Target sensor (ov8856 ultrawide, cam2 / camera_main_two) hardware reference:
 *   - I2C bus / addr  : i2c7 @ 0x10 (chip ID 0x00885a @ reg 0x300a)
 *   - MCLK            : GPIO 121 (PINMUX_GPIO121__FUNC_CMMCLK3, 24 MHz)
 *   - RESET           : GPIO 125 (GPIO_ACTIVE_LOW)
 *   - PDN / LDO EN    : GPIO 123 (shared in stock DTBO with vcama/vcamd)
 *   - MIPI_SWITCH     : GPIO 94  (cam_mipi_switch_sel)
 *   - Link freqs      : 720000000 Hz and 360000000 Hz (both required by ov8856.c)
 */
#define OV8856_I2C_BUS			7
#define OV8856_I2C_ADDR			0x10
#define OV8856_CHIP_ID_REG		0x300a
#define OV8856_CHIP_ID_VAL		0x00885a
#define OV8856_GPIO_MCLK		121
#define OV8856_GPIO_RESET		125
#define OV8856_GPIO_MIPI_SWITCH		94
#define OV8856_LINK_FREQ_HIGH_HZ	720000000ULL
#define OV8856_LINK_FREQ_LOW_HZ		360000000ULL
#define OV8856_DEF_WIDTH		1632U
#define OV8856_DEF_HEIGHT		1224U
#define OV8856_MAX_WIDTH		3264U
#define OV8856_MAX_HEIGHT		2448U

static bool enable_hw;
module_param(enable_hw, bool, 0444);
MODULE_PARM_DESC(enable_hw,
		 "Enable optional PM/clocks, MMIO mapping, and status register dump (default: 0 = safe probe)");

static bool register_v4l2;
module_param(register_v4l2, bool, 0444);
MODULE_PARM_DESC(register_v4l2,
		 "Register minimal V4L2 device and /dev/video* skeleton node (default: 0 = disabled)");

enum mt6785_cam_role {
	MT6785_CAM_ROLE_SENINF = 0,
	MT6785_CAM_ROLE_CAMSV,
};

/*
 * Optional clock names documented in docs/CAMERA-BRINGUP-PHASE1.md:
 *   - SENINF: cam_seninf, top_seninf0, top_seninf1, top_seninf2
 *   - CAMSV / CG: cam_main, cam_tg, camsv, cam_larb6, cam_gals
 */
static const char *const mt6785_cam_clk_names[] = {
	"cam_seninf",
	"top_seninf0",
	"top_seninf1",
	"top_seninf2",
	"cam_main",
	"cam_tg",
	"camsv",
	"cam_larb6",
	"cam_gals",
};

#define MT6785_CAM_NUM_CLKS	ARRAY_SIZE(mt6785_cam_clk_names)

struct mt6785_csi2_cfg {
	u8 data_lanes;
	u8 seninf_idx;
	u8 mux_idx;
	u8 camsv_idx;
	u32 mipi_switch_gpio;
	u64 link_freq_hz;
};

#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
struct mt6785_cam_buf {
	struct vb2_v4l2_buffer vb;
	struct list_head list;
	dma_addr_t dma_addr;
};
#endif

struct mt6785_seninf_camsv {
	struct device *dev;
	enum mt6785_cam_role role;

	void __iomem *seninf_base;
	void __iomem *mipi_rx_base;
	void __iomem *camsv1_base;

	struct clk *clks[MT6785_CAM_NUM_CLKS];
	unsigned int num_clks_found;
	bool clks_enabled;

	int irq;
	bool irq_requested;
	bool pm_enabled;

	struct mt6785_csi2_cfg csi2_cfg;

	/* V4L2 + Phase 1g async/vb2 scaffolds (registered only when register_v4l2=1) */
	struct mutex v4l2_lock;
	struct v4l2_device v4l2_dev;
	struct video_device vdev;
	struct v4l2_pix_format pix_fmt;
	bool v4l2_registered;
	bool vdev_registered;

#if IS_ENABLED(CONFIG_V4L2_ASYNC)
	struct v4l2_async_notifier notifier;
	struct v4l2_subdev *sensor_sd;
	bool notifier_registered;
#endif

#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
	struct vb2_queue vb2_q;
	spinlock_t buf_lock;
	struct list_head queued_list;
	struct mt6785_cam_buf *active_buf;
	unsigned int sequence;
	bool streaming;
	bool vb2_initialized;
#endif
};

static int mt6785_cam_clks_get_optional(struct mt6785_seninf_camsv *priv)
{
	struct device *dev = priv->dev;
	unsigned int i;

	priv->num_clks_found = 0;

	for (i = 0; i < MT6785_CAM_NUM_CLKS; i++) {
		struct clk *clk;

		clk = devm_clk_get_optional(dev, mt6785_cam_clk_names[i]);
		if (IS_ERR(clk))
			return dev_err_probe(dev, PTR_ERR(clk),
					     "failed to get optional clock '%s'\n",
					     mt6785_cam_clk_names[i]);

		priv->clks[i] = clk;
		if (clk)
			priv->num_clks_found++;
	}

	dev_info(dev, "acquired %u/%zu optional camera clocks from DT\n",
		 priv->num_clks_found, MT6785_CAM_NUM_CLKS);

	return 0;
}

static int mt6785_cam_clks_enable(struct mt6785_seninf_camsv *priv)
{
	unsigned int i;
	int ret;

	if (priv->clks_enabled || !priv->num_clks_found)
		return 0;

	for (i = 0; i < MT6785_CAM_NUM_CLKS; i++) {
		if (!priv->clks[i])
			continue;

		ret = clk_prepare_enable(priv->clks[i]);
		if (ret) {
			dev_err(priv->dev, "failed to enable clock '%s': %d\n",
				mt6785_cam_clk_names[i], ret);
			while (i--) {
				if (priv->clks[i])
					clk_disable_unprepare(priv->clks[i]);
			}
			return ret;
		}
	}

	priv->clks_enabled = true;
	return 0;
}

static void mt6785_cam_clks_disable(struct mt6785_seninf_camsv *priv)
{
	unsigned int i = MT6785_CAM_NUM_CLKS;

	if (!priv->clks_enabled)
		return;

	while (i--) {
		if (priv->clks[i])
			clk_disable_unprepare(priv->clks[i]);
	}

	priv->clks_enabled = false;
}

/*
 * Phase 1b helper stubs for CSI-2 D-PHY (mipi_rx_ana) and SENINF->CAMSV1 mux.
 * Read-only / logging only in Phase 1b; actual register programming moves to
 * Phase 1c once MT6785_POWER_DOMAIN_CAM and ov8856 power-on are validated.
 */
static void mt6785_csi2_init_default_cfg(struct mt6785_csi2_cfg *cfg)
{
	cfg->data_lanes = 4;
	cfg->seninf_idx = 1;
	cfg->mux_idx = 0;
	cfg->camsv_idx = 1;
	cfg->mipi_switch_gpio = OV8856_GPIO_MIPI_SWITCH;
	cfg->link_freq_hz = OV8856_LINK_FREQ_HIGH_HZ;
}

static void mt6785_mipi_rx_prepare_stub(struct mt6785_seninf_camsv *priv)
{
	const struct mt6785_csi2_cfg *cfg = &priv->csi2_cfg;

	/*
	 * TODO (Phase 1c):
	 *   - Program mipi_rx_ana_csi* lane swap, HS termination, and settle
	 *     timing for ov8856 (i2c7 @0x10, 2 or 4 D-PHY lanes, link freqs
	 *     720 MHz / 360 MHz, MCLK=GPIO 121, RESET=GPIO 125 ACTIVE_LOW).
	 */
	dev_info(priv->dev,
		 "CSI-2 D-PHY stub: ov8856(i2c%u @0x%02x) lanes=%u link_freq=%llu Hz (alt %llu Hz)\n",
		 OV8856_I2C_BUS, OV8856_I2C_ADDR, cfg->data_lanes,
		 cfg->link_freq_hz, OV8856_LINK_FREQ_LOW_HZ);
}

static void mt6785_seninf_mux_route_stub(struct mt6785_seninf_camsv *priv)
{
	const struct mt6785_csi2_cfg *cfg = &priv->csi2_cfg;

	/*
	 * TODO (Phase 1c):
	 *   - Validate GPIO 94 (cam_mipi_switch_sel) routing for ov8856.
	 *   - Program SENINF_TOP_MUX_CTRL and SENINF_CTRL to route
	 *     SENINF%u -> MUX%u -> CAMSV%u on s_stream(1).
	 */
	dev_info(priv->dev,
		 "SENINF mux stub: SENINF%u -> MUX%u -> CAMSV%u (MIPI_SWITCH=GPIO%u, MCLK=GPIO%u, RST=GPIO%u ACTIVE_LOW)\n",
		 cfg->seninf_idx, cfg->mux_idx, cfg->camsv_idx,
		 cfg->mipi_switch_gpio, OV8856_GPIO_MCLK, OV8856_GPIO_RESET);
}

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

	dev_info(dev, "seninf regs: top_mux0[+0x10]=0x%08x top_mux1[+0x14]=0x%08x cam_mux1[+0x404]=0x%08x s1_ctrl[+0x200]=0x%08x s1_csi2[+0xa00]=0x%08x s1_mux[+0xd00]=0x%08x\n",
		 readl(priv->seninf_base + SENINF_TOP_MUX_CTRL_0_OFFSET),
		 readl(priv->seninf_base + SENINF_TOP_MUX_CTRL_1_OFFSET),
		 readl(priv->seninf_base + SENINF_CAM_MUX_CTRL1_OFFSET),
		 readl(priv->seninf_base + SENINF1_CTRL_OFFSET),
		 readl(priv->seninf_base + SENINF1_CSI2_EN_OFFSET),
		 readl(priv->seninf_base + SENINF1_MUX_CTRL_0_OFFSET));

	dev_info(dev, "mipi_rx_ana regs: csi0a[+0x00]=0x%08x csi0a[+0x04]=0x%08x csi1a[+0x1000]=0x%08x csi2a[+0x2000]=0x%08x\n",
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET),
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_STAT_OFFSET),
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI1A_OFFSET),
		 readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI2A_OFFSET));

	dev_info(dev, "camsv1 regs: en[+0x510]=0x%08x fmt[+0x514]=0x%08x int_en[+0x518]=0x%08x int_st[+0x51c]=0x%08x sw_ctl[+0x520]=0x%08x vf[+0x234]=0x%08x\n",
		 readl(priv->camsv1_base + CAMSV_MODULE_EN),
		 readl(priv->camsv1_base + CAMSV_FMT_SEL),
		 readl(priv->camsv1_base + CAMSV_INT_EN),
		 readl(priv->camsv1_base + CAMSV_INT_STATUS),
		 readl(priv->camsv1_base + CAMSV_SW_CTL),
		 readl(priv->camsv1_base + CAMSV_VF_CON));

	return 0;
}

/* --- Phase 1j SENINF + MIPI_RX_ANA MMIO helpers (strictly guarded by enable_hw) --- */

static u32 mt6785_seninf_inst_offset(const struct mt6785_csi2_cfg *cfg)
{
	unsigned int idx = cfg->seninf_idx > 0 ? cfg->seninf_idx - 1 : 0;

	if (idx >= SENINF_MAX_INSTANCES)
		idx = 0;

	return idx * SENINF_INSTANCE_STRIDE;
}

static void mt6785_seninf_hw_enable(struct mt6785_seninf_camsv *priv)
{
	const struct mt6785_csi2_cfg *cfg = &priv->csi2_cfg;
	u32 inst_off;
	u32 lane_mask;
	u32 top_mux_reg;
	u32 top_mux_shift;
	u32 cam_mux_reg;
	u32 cam_mux_shift;
	u32 seninf_src;
	u32 val;

	if (!enable_hw || !priv->seninf_base)
		return;

	inst_off = mt6785_seninf_inst_offset(cfg);
	seninf_src = cfg->seninf_idx > 0 ? cfg->seninf_idx - 1 : 0;

	/*
	 * 1. Bring up MIPI_RX_ANA bandgap core + LPF before enabling CSI-2 RX.
	 *    TODO: verify which CSIxA/B window (CSI0A vs CSI1A/2A) carries
	 *    ov8856 after GPIO 94 (cam_mipi_switch_sel) on begonia hardware.
	 */
	if (priv->mipi_rx_base) {
		val = readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET);
		val |= MIPI_RX_ANA_BG_CORE_EN; /* TODO: verify */
		writel(val, priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET);
		udelay(30);
		val |= MIPI_RX_ANA_BG_LPF_EN; /* TODO: verify */
		writel(val, priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET);
	}

	/* 2. Clear stale CSI-2 IRQ status (W1C at +0x0ac8) */
	writel(SENINF_CSI2_IRQ_CLEAR_ALL,
	       priv->seninf_base + inst_off + SENINF1_CSI2_IRQ_ST_OFFSET);

	/* 3. Enable SENINF CSI-2 sub-block (+0x0210) and pulse SW reset */
	val = readl(priv->seninf_base + inst_off + SENINF1_CSI2_CTRL_OFFSET);
	val |= SENINF_CSI2_CTRL_EN; /* TODO: verify */
	writel(val | SENINF_CSI2_CTRL_SW_RST, /* TODO: verify */
	       priv->seninf_base + inst_off + SENINF1_CSI2_CTRL_OFFSET);
	writel(val & ~SENINF_CSI2_CTRL_SW_RST, /* TODO: verify */
	       priv->seninf_base + inst_off + SENINF1_CSI2_CTRL_OFFSET);

	/* 4. Enable SENINF instance core (+0x0200) */
	val = readl(priv->seninf_base + inst_off + SENINF1_CTRL_OFFSET);
	writel(val | SENINF_CTRL_EN,
	       priv->seninf_base + inst_off + SENINF1_CTRL_OFFSET);

	/* 5. Enable CSI-2 data lanes (+0x0a00) */
	lane_mask = (cfg->data_lanes == 2) ?
		    SENINF_CSI2_EN_2LANE_MASK : SENINF_CSI2_EN_4LANE_MASK;
	val = readl(priv->seninf_base + inst_off + SENINF1_CSI2_EN_OFFSET);
	val &= ~SENINF_CSI2_EN_4LANE_MASK; /* TODO: verify */
	val |= lane_mask; /* TODO: verify */
	writel(val, priv->seninf_base + inst_off + SENINF1_CSI2_EN_OFFSET);

	/*
	 * 6. Route SENINFx -> MUXy via SENINF_TOP_MUX_CTRL_0/1 (+0x0010/+0x0014).
	 *    TODO: verify nibble stride and exact source ID for ov8856 on MT6785.
	 */
	top_mux_reg = (cfg->mux_idx < 4) ?
		      SENINF_TOP_MUX_CTRL_0_OFFSET :
		      SENINF_TOP_MUX_CTRL_1_OFFSET;
	top_mux_shift = (cfg->mux_idx % 4) * 4; /* TODO: verify */
	val = readl(priv->seninf_base + top_mux_reg);
	val &= ~(SENINF_TOP_MUX_NIBBLE_MASK << top_mux_shift); /* TODO: verify */
	val |= (seninf_src & SENINF_TOP_MUX_NIBBLE_MASK) << top_mux_shift;
	writel(val, priv->seninf_base + top_mux_reg);

	/*
	 * 7. Route MUXy -> CAMSV1 via SENINF_CAM_MUX_CTRL1/2 (+0x0404/+0x0408).
	 *    TODO: verify CAMSV1 field index and mux value on MT6785.
	 */
	cam_mux_reg = (cfg->camsv_idx < 4) ?
		      SENINF_CAM_MUX_CTRL1_OFFSET :
		      SENINF_CAM_MUX_CTRL2_OFFSET;
	cam_mux_shift = (cfg->camsv_idx % 4) * 4; /* TODO: verify */
	val = readl(priv->seninf_base + cam_mux_reg);
	val &= ~(SENINF_CAM_MUX_NIBBLE_MASK << cam_mux_shift); /* TODO: verify */
	val |= (cfg->mux_idx & SENINF_CAM_MUX_NIBBLE_MASK) << cam_mux_shift;
	writel(val, priv->seninf_base + cam_mux_reg);

	/* 8. Pulse MUX SW reset and enable SENINFx_MUX_CTRL_0 (+0x0d00) */
	val = readl(priv->seninf_base + inst_off + SENINF1_MUX_CTRL_0_OFFSET);
	writel(val | SENINF_MUX_CTRL_0_SW_RST, /* TODO: verify */
	       priv->seninf_base + inst_off + SENINF1_MUX_CTRL_0_OFFSET);
	val = (val & ~SENINF_MUX_CTRL_0_SW_RST) | SENINF_MUX_CTRL_0_EN;
	writel(val, priv->seninf_base + inst_off + SENINF1_MUX_CTRL_0_OFFSET);
}

static void mt6785_seninf_hw_disable(struct mt6785_seninf_camsv *priv)
{
	const struct mt6785_csi2_cfg *cfg = &priv->csi2_cfg;
	u32 inst_off;
	u32 val;

	if (!enable_hw || !priv->seninf_base)
		return;

	inst_off = mt6785_seninf_inst_offset(cfg);

	/* 1. Disable SENINF MUX (+0x0d00) */
	val = readl(priv->seninf_base + inst_off + SENINF1_MUX_CTRL_0_OFFSET);
	writel(val & ~SENINF_MUX_CTRL_0_EN,
	       priv->seninf_base + inst_off + SENINF1_MUX_CTRL_0_OFFSET);

	/* 2. Disable CSI-2 data lanes (+0x0a00) and clear pending W1C IRQs (+0x0ac8) */
	val = readl(priv->seninf_base + inst_off + SENINF1_CSI2_EN_OFFSET);
	writel(val & ~SENINF_CSI2_EN_4LANE_MASK, /* TODO: verify */
	       priv->seninf_base + inst_off + SENINF1_CSI2_EN_OFFSET);
	writel(SENINF_CSI2_IRQ_CLEAR_ALL,
	       priv->seninf_base + inst_off + SENINF1_CSI2_IRQ_ST_OFFSET);

	/* 3. Disable SENINF CSI-2 sub-block (+0x0210) and core (+0x0200) */
	val = readl(priv->seninf_base + inst_off + SENINF1_CSI2_CTRL_OFFSET);
	writel(val & ~SENINF_CSI2_CTRL_EN, /* TODO: verify */
	       priv->seninf_base + inst_off + SENINF1_CSI2_CTRL_OFFSET);

	val = readl(priv->seninf_base + inst_off + SENINF1_CTRL_OFFSET);
	writel(val & ~SENINF_CTRL_EN,
	       priv->seninf_base + inst_off + SENINF1_CTRL_OFFSET);

	/* 4. Power down MIPI_RX_ANA bandgap LPF then core */
	if (priv->mipi_rx_base) {
		val = readl(priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET);
		val &= ~MIPI_RX_ANA_BG_LPF_EN; /* TODO: verify */
		writel(val, priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET);
		val &= ~MIPI_RX_ANA_BG_CORE_EN; /* TODO: verify */
		writel(val, priv->mipi_rx_base + MIPI_RX_ANA_CSI0A_OFFSET);
	}
}

/* --- Phase 1i CAMSV1 MMIO helpers (strictly guarded by enable_hw) --- */

static void mt6785_camsv1_sw_reset(struct mt6785_seninf_camsv *priv)
{
	u32 val;
	int ret;

	if (!enable_hw || !priv->camsv1_base)
		return;

	/*
	 * Exact MT6785 CAMSV reset sequence from stock mt6785/camera_isp.c:5152-5175:
	 *   SW_CTL(+0x0520): 0x4 -> 0x0 -> 0x1 -> poll == 0x3 -> 0x0,
	 *   then clear CMOS_EN (BIT(0)) in CAMSV_TG_SEN_MODE (+0x0230).
	 */
	writel(CAMSV_SW_CTL_IMGO_RST_TRIG, priv->camsv1_base + CAMSV_SW_CTL);
	writel(0, priv->camsv1_base + CAMSV_SW_CTL);
	writel(CAMSV_SW_CTL_SW_RST, priv->camsv1_base + CAMSV_SW_CTL);

	ret = readl_poll_timeout_atomic(priv->camsv1_base + CAMSV_SW_CTL, val,
					(val & CAMSV_SW_CTL_RST_DONE_MASK) ==
					CAMSV_SW_CTL_RST_DONE_MASK,
					50, 10000);
	if (ret)
		dev_warn(priv->dev,
			 "CAMSV1 SW reset idle timeout (SW_CTL=0x%08x)\n", val);

	writel(0, priv->camsv1_base + CAMSV_SW_CTL);

	val = readl(priv->camsv1_base + CAMSV_TG_SEN_MODE);
	writel(val & ~CAMSV_TG_SEN_MODE_CMOS_EN,
	       priv->camsv1_base + CAMSV_TG_SEN_MODE);
}

static void mt6785_camsv1_program_dma_addr(struct mt6785_seninf_camsv *priv,
					   dma_addr_t dma_addr)
{
	if (!enable_hw || !priv->camsv1_base)
		return;

	writel(lower_32_bits(dma_addr),
	       priv->camsv1_base + CAMSV_IMGO_BASE_ADDR);
}

static void mt6785_camsv1_hw_start(struct mt6785_seninf_camsv *priv,
				   dma_addr_t dma_addr)
{
	u32 val;

	if (!enable_hw || !priv->camsv1_base)
		return;

	mt6785_camsv1_sw_reset(priv);

	/* Clear stale interrupt status (read-to-clear on MT6785 CAMSV) */
	(void)readl(priv->camsv1_base + CAMSV_INT_STATUS);

	/* Program verified IMGO base address and keep FBC disabled for single-buf start */
	mt6785_camsv1_program_dma_addr(priv, dma_addr);
	writel(0, priv->camsv1_base + CAMSV_FBC_IMGO_CTL1);
	writel(0, priv->camsv1_base + CAMSV_FBC_IMGO_CTL2);

	/* Enable IMGO DMA in CAMSV_MODULE_EN (+0x0510) */
	val = readl(priv->camsv1_base + CAMSV_MODULE_EN);
	writel(val | CAMSV_MODULE_EN_IMGO_EN,
	       priv->camsv1_base + CAMSV_MODULE_EN);

	/* Enable SOF + Pass1 Done IRQs in CAMSV_INT_EN (+0x0518) */
	writel(CAMSV_INT_SOF_ST | CAMSV_INT_PASS1_DON_ST |
	       CAMSV_INT_SW_PASS1_DON_ST,
	       priv->camsv1_base + CAMSV_INT_EN);

	/* Enable TG CMOS input (+0x0230) and ViewFinder data (+0x0234) */
	val = readl(priv->camsv1_base + CAMSV_TG_SEN_MODE);
	writel(val | CAMSV_TG_SEN_MODE_CMOS_EN,
	       priv->camsv1_base + CAMSV_TG_SEN_MODE);

	val = readl(priv->camsv1_base + CAMSV_VF_CON);
	writel(val | CAMSV_VF_CON_VFDATA_EN,
	       priv->camsv1_base + CAMSV_VF_CON);
}

static void mt6785_camsv1_hw_stop(struct mt6785_seninf_camsv *priv)
{
	u32 val;

	if (!enable_hw || !priv->camsv1_base)
		return;

	/* Disable ViewFinder data (+0x0234) */
	val = readl(priv->camsv1_base + CAMSV_VF_CON);
	writel(val & ~CAMSV_VF_CON_VFDATA_EN,
	       priv->camsv1_base + CAMSV_VF_CON);

	/* Mask interrupts (+0x0518) and drain read-to-clear status (+0x051c) */
	writel(0, priv->camsv1_base + CAMSV_INT_EN);
	(void)readl(priv->camsv1_base + CAMSV_INT_STATUS);

	/* Disable IMGO DMA (+0x0510) */
	val = readl(priv->camsv1_base + CAMSV_MODULE_EN);
	writel(val & ~CAMSV_MODULE_EN_IMGO_EN,
	       priv->camsv1_base + CAMSV_MODULE_EN);

	/* Return CAMSV1 + TG CMOS to idle via verified SW_CTL reset */
	mt6785_camsv1_sw_reset(priv);
}

/* --- Phase 1g/1i CAMSV1 IRQ handler (GIC_SPI 279) --- */

static irqreturn_t mt6785_camsv1_irq_handler(int irq, void *dev_id)
{
	struct mt6785_seninf_camsv *priv = dev_id;
	u32 status;

	if (!enable_hw || !priv->camsv1_base)
		return IRQ_NONE;

	status = readl(priv->camsv1_base + CAMSV_INT_STATUS);
	if (!status)
		return IRQ_NONE;

	/*
	 * MT6785 CAMSV_INT_STATUS (+0x051c) is read-to-clear by default
	 * (verified in stock mt6785/camera_isp.c ISP_Irq_CAMSV, which only
	 * reads CAMSV_REG_INT_STATUS without writing back). Do not write back
	 * unless INT_WCLR_EN is explicitly enabled in CAMSV_INT_EN.
	 */

#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
	if (status & (CAMSV_INT_PASS1_DON_ST | CAMSV_INT_SW_PASS1_DON_ST)) {
		struct mt6785_cam_buf *done_buf;
		struct mt6785_cam_buf *next_buf;
		unsigned long flags;

		spin_lock_irqsave(&priv->buf_lock, flags);
		if (priv->streaming && priv->active_buf) {
			done_buf = priv->active_buf;
			done_buf->vb.vb2_buf.timestamp = ktime_get_ns();
			done_buf->vb.sequence = priv->sequence++;
			done_buf->vb.field = V4L2_FIELD_NONE;
			vb2_buffer_done(&done_buf->vb.vb2_buf,
					VB2_BUF_STATE_DONE);

			if (!list_empty(&priv->queued_list)) {
				next_buf = list_first_entry(&priv->queued_list,
							    struct mt6785_cam_buf,
							    list);
				list_del_init(&next_buf->list);
				priv->active_buf = next_buf;
				mt6785_camsv1_program_dma_addr(priv,
							       next_buf->dma_addr);
			} else {
				priv->active_buf = NULL;
			}
		}
		spin_unlock_irqrestore(&priv->buf_lock, flags);
	}
#endif

	return IRQ_HANDLED;
}

/* --- Phase 1c v4l2-async notifier scaffold (ov8856 @ i2c7 0x10) --- */

#if IS_ENABLED(CONFIG_V4L2_ASYNC)
static int mt6785_cam_async_bound(struct v4l2_async_notifier *notifier,
				  struct v4l2_subdev *subdev,
				  struct v4l2_async_connection *asc)
{
	struct mt6785_seninf_camsv *priv =
		container_of(notifier, struct mt6785_seninf_camsv, notifier);

	priv->sensor_sd = subdev;
	dev_info(priv->dev,
		 "v4l2-async bound subdev '%s' (target ov8856 @ i2c%u 0x%02x)\n",
		 subdev->name, OV8856_I2C_BUS, OV8856_I2C_ADDR);
	return 0;
}

static void mt6785_cam_async_unbind(struct v4l2_async_notifier *notifier,
				    struct v4l2_subdev *subdev,
				    struct v4l2_async_connection *asc)
{
	struct mt6785_seninf_camsv *priv =
		container_of(notifier, struct mt6785_seninf_camsv, notifier);

	if (priv->sensor_sd == subdev)
		priv->sensor_sd = NULL;

	dev_info(priv->dev, "v4l2-async unbound subdev '%s'\n", subdev->name);
}

static int mt6785_cam_async_complete(struct v4l2_async_notifier *notifier)
{
	struct mt6785_seninf_camsv *priv =
		container_of(notifier, struct mt6785_seninf_camsv, notifier);
	int ret;

	ret = v4l2_device_register_subdev_nodes(&priv->v4l2_dev);
	if (ret) {
		dev_err(priv->dev,
			"failed to register v4l2 subdev nodes: %d\n", ret);
		return ret;
	}

	dev_info(priv->dev, "v4l2-async notifier complete\n");
	return 0;
}

static const struct v4l2_async_notifier_operations mt6785_cam_async_ops = {
	.bound = mt6785_cam_async_bound,
	.unbind = mt6785_cam_async_unbind,
	.complete = mt6785_cam_async_complete,
};

static int mt6785_cam_async_register(struct mt6785_seninf_camsv *priv)
{
	struct fwnode_handle *fwnode = dev_fwnode(priv->dev);
	struct fwnode_handle *ep;
	unsigned int num_eps = 0;
	int ret;

	ep = fwnode ? fwnode_graph_get_next_endpoint(fwnode, NULL) : NULL;
	if (!ep) {
		if (enable_hw)
			dev_info(priv->dev,
				 "v4l2-async: no DT endpoints found; skipping notifier (target ov8856 @ i2c%u 0x%02x)\n",
				 OV8856_I2C_BUS, OV8856_I2C_ADDR);
		return 0;
	}

	v4l2_async_nf_init(&priv->notifier, &priv->v4l2_dev);

	for (; ep; ep = fwnode_graph_get_next_endpoint(fwnode, ep)) {
		struct v4l2_async_connection *asc;

		asc = v4l2_async_nf_add_fwnode_remote(&priv->notifier, ep,
						      struct v4l2_async_connection);
		if (IS_ERR(asc)) {
			ret = PTR_ERR(asc);
			dev_err(priv->dev,
				"failed to add remote async endpoint: %d\n",
				ret);
			fwnode_handle_put(ep);
			v4l2_async_nf_cleanup(&priv->notifier);
			return ret;
		}
		num_eps++;
	}

	priv->notifier.ops = &mt6785_cam_async_ops;
	ret = v4l2_async_nf_register(&priv->notifier);
	if (ret) {
		dev_err(priv->dev,
			"failed to register v4l2-async notifier: %d\n", ret);
		v4l2_async_nf_cleanup(&priv->notifier);
		return ret;
	}

	priv->notifier_registered = true;
	dev_info(priv->dev,
		 "registered v4l2-async notifier with %u endpoint(s) (target ov8856 @ i2c%u 0x%02x)\n",
		 num_eps, OV8856_I2C_BUS, OV8856_I2C_ADDR);
	return 0;
}

static void mt6785_cam_async_unregister(struct mt6785_seninf_camsv *priv)
{
	if (!priv->notifier_registered)
		return;

	v4l2_async_nf_unregister(&priv->notifier);
	v4l2_async_nf_cleanup(&priv->notifier);
	priv->notifier_registered = false;
	priv->sensor_sd = NULL;
}
#else
static int mt6785_cam_async_register(struct mt6785_seninf_camsv *priv)
{
	dev_info(priv->dev,
		 "CONFIG_V4L2_ASYNC disabled; skipping async sensor notifier\n");
	return 0;
}

static void mt6785_cam_async_unregister(struct mt6785_seninf_camsv *priv)
{
}
#endif

/* --- Phase 1g vb2_dma_contig capture queue scaffold --- */

#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
static void mt6785_vb2_return_all_buffers(struct mt6785_seninf_camsv *priv,
					  enum vb2_buffer_state state)
{
	struct mt6785_cam_buf *buf, *tmp;
	unsigned long flags;

	spin_lock_irqsave(&priv->buf_lock, flags);
	if (priv->active_buf) {
		vb2_buffer_done(&priv->active_buf->vb.vb2_buf, state);
		priv->active_buf = NULL;
	}
	list_for_each_entry_safe(buf, tmp, &priv->queued_list, list) {
		list_del_init(&buf->list);
		vb2_buffer_done(&buf->vb.vb2_buf, state);
	}
	spin_unlock_irqrestore(&priv->buf_lock, flags);
}

static int mt6785_vb2_queue_setup(struct vb2_queue *q,
				  unsigned int *num_buffers,
				  unsigned int *num_planes,
				  unsigned int sizes[],
				  struct device *alloc_devs[])
{
	struct mt6785_seninf_camsv *priv = vb2_get_drv_priv(q);
	unsigned int size = priv->pix_fmt.sizeimage;

	if (*num_planes) {
		if (*num_planes != 1 || sizes[0] < size)
			return -EINVAL;
		return 0;
	}

	*num_planes = 1;
	sizes[0] = size;
	return 0;
}

static int mt6785_vb2_buf_prepare(struct vb2_buffer *vb)
{
	struct mt6785_seninf_camsv *priv = vb2_get_drv_priv(vb->vb2_queue);
	unsigned int size = priv->pix_fmt.sizeimage;

	if (vb2_plane_size(vb, 0) < size) {
		dev_err(priv->dev,
			"vb2 buffer too small (%lu < %u)\n",
			vb2_plane_size(vb, 0), size);
		return -EINVAL;
	}

	vb2_set_plane_payload(vb, 0, size);
	return 0;
}

static void mt6785_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct mt6785_seninf_camsv *priv = vb2_get_drv_priv(vb->vb2_queue);
	struct vb2_v4l2_buffer *vbuf = to_vb2_v4l2_buffer(vb);
	struct mt6785_cam_buf *buf =
		container_of(vbuf, struct mt6785_cam_buf, vb);
	unsigned long flags;

	buf->dma_addr = vb2_dma_contig_plane_dma_addr(vb, 0);

	spin_lock_irqsave(&priv->buf_lock, flags);
	if (priv->streaming && !priv->active_buf) {
		priv->active_buf = buf;
		if (enable_hw)
			mt6785_camsv1_program_dma_addr(priv, buf->dma_addr);
	} else {
		list_add_tail(&buf->list, &priv->queued_list);
	}
	spin_unlock_irqrestore(&priv->buf_lock, flags);
}

static int mt6785_vb2_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct mt6785_seninf_camsv *priv = vb2_get_drv_priv(q);
	struct mt6785_cam_buf *first_buf = NULL;
	unsigned long flags;

	if (!enable_hw) {
		dev_warn(priv->dev,
			 "vb2 start_streaming refused: enable_hw=0 (safe mode)\n");
		mt6785_vb2_return_all_buffers(priv, VB2_BUF_STATE_QUEUED);
		return -ENODEV;
	}

	spin_lock_irqsave(&priv->buf_lock, flags);
	priv->sequence = 0;
	if (!priv->active_buf && !list_empty(&priv->queued_list)) {
		first_buf = list_first_entry(&priv->queued_list,
					     struct mt6785_cam_buf, list);
		list_del_init(&first_buf->list);
		priv->active_buf = first_buf;
	}
	priv->streaming = true;
	spin_unlock_irqrestore(&priv->buf_lock, flags);

	if (enable_hw) {
		mt6785_seninf_hw_enable(priv);
		mt6785_camsv1_hw_start(priv,
				       first_buf ? first_buf->dma_addr : 0);
	}

	dev_info(priv->dev,
		 "vb2_dma_contig start_streaming (Phase 1j, queued=%u, %ux%u, active_dma=%pad, irq=%d)\n",
		 count, priv->pix_fmt.width, priv->pix_fmt.height,
		 first_buf ? &first_buf->dma_addr : NULL, priv->irq);
	return 0;
}

static void mt6785_vb2_stop_streaming(struct vb2_queue *q)
{
	struct mt6785_seninf_camsv *priv = vb2_get_drv_priv(q);
	unsigned long flags;

	spin_lock_irqsave(&priv->buf_lock, flags);
	priv->streaming = false;
	spin_unlock_irqrestore(&priv->buf_lock, flags);

	if (enable_hw) {
		mt6785_camsv1_hw_stop(priv);
		mt6785_seninf_hw_disable(priv);
	}

	if (priv->irq_requested && priv->irq > 0)
		synchronize_irq(priv->irq);

	mt6785_vb2_return_all_buffers(priv, VB2_BUF_STATE_ERROR);
	dev_info(priv->dev, "vb2_dma_contig stop_streaming (Phase 1j)\n");
}

static const struct vb2_ops mt6785_vb2_ops = {
	.queue_setup = mt6785_vb2_queue_setup,
	.buf_prepare = mt6785_vb2_buf_prepare,
	.buf_queue = mt6785_vb2_buf_queue,
	.start_streaming = mt6785_vb2_start_streaming,
	.stop_streaming = mt6785_vb2_stop_streaming,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
};

static int mt6785_cam_vb2_init(struct mt6785_seninf_camsv *priv)
{
	struct vb2_queue *q = &priv->vb2_q;
	int ret;

	q->type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	q->io_modes = VB2_MMAP | VB2_DMABUF;
	q->drv_priv = priv;
	q->buf_struct_size = sizeof(struct mt6785_cam_buf);
	q->ops = &mt6785_vb2_ops;
	q->mem_ops = &vb2_dma_contig_memops;
	q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	q->min_queued_buffers = 2;
	q->lock = &priv->v4l2_lock;
	q->dev = priv->dev;

	ret = vb2_queue_init(q);
	if (ret) {
		dev_err(priv->dev, "failed to init vb2_queue: %d\n", ret);
		return ret;
	}

	priv->vb2_initialized = true;
	return 0;
}

static void mt6785_cam_vb2_release(struct mt6785_seninf_camsv *priv)
{
	if (!priv->vb2_initialized)
		return;

	vb2_queue_release(&priv->vb2_q);
	priv->vb2_initialized = false;
}
#else
static int mt6785_cam_vb2_init(struct mt6785_seninf_camsv *priv)
{
	dev_info(priv->dev,
		 "CONFIG_VIDEOBUF2_DMA_CONTIG disabled; vb2 DMA capture scaffold inactive\n");
	return 0;
}

static void mt6785_cam_vb2_release(struct mt6785_seninf_camsv *priv)
{
}
#endif

/* --- V4L2 skeleton + Phase 1c hooks (guarded by register_v4l2=1) --- */

static void mt6785_fill_pix_fmt(struct v4l2_pix_format *pix, u32 width,
				u32 height, u32 pixelformat)
{
	pix->width = clamp_t(u32, ALIGN(width, 16), 64, OV8856_MAX_WIDTH);
	pix->height = clamp_t(u32, ALIGN(height, 2), 64, OV8856_MAX_HEIGHT);
	pix->pixelformat = (pixelformat == V4L2_PIX_FMT_SGRBG10) ?
			   V4L2_PIX_FMT_SGRBG10 : V4L2_PIX_FMT_SBGGR10;
	pix->field = V4L2_FIELD_NONE;
	pix->bytesperline = pix->width * 2; /* 16-bit unpacked RAW10 */
	pix->sizeimage = pix->bytesperline * pix->height;
	pix->colorspace = V4L2_COLORSPACE_RAW;
}

static int mt6785_vidioc_querycap(struct file *file, void *fh,
				  struct v4l2_capability *cap)
{
	struct mt6785_seninf_camsv *priv = video_drvdata(file);

	strscpy(cap->driver, MT6785_CAM_DRV_NAME, sizeof(cap->driver));
	strscpy(cap->card, "MT6785 SENINF/CAMSV1 (Phase 1j)", sizeof(cap->card));
	snprintf(cap->bus_info, sizeof(cap->bus_info), "platform:%s",
		 dev_name(priv->dev));
	return 0;
}

static int mt6785_vidioc_enum_fmt(struct file *file, void *fh,
				  struct v4l2_fmtdesc *f)
{
	switch (f->index) {
	case 0:
		f->pixelformat = V4L2_PIX_FMT_SBGGR10;
		return 0;
	case 1:
		f->pixelformat = V4L2_PIX_FMT_SGRBG10;
		return 0;
	default:
		return -EINVAL;
	}
}

static int mt6785_vidioc_g_fmt(struct file *file, void *fh,
			       struct v4l2_format *f)
{
	struct mt6785_seninf_camsv *priv = video_drvdata(file);

	f->fmt.pix = priv->pix_fmt;
	return 0;
}

static int mt6785_vidioc_try_fmt(struct file *file, void *fh,
				 struct v4l2_format *f)
{
	mt6785_fill_pix_fmt(&f->fmt.pix, f->fmt.pix.width, f->fmt.pix.height,
			    f->fmt.pix.pixelformat);
	return 0;
}

static int mt6785_vidioc_s_fmt(struct file *file, void *fh,
			       struct v4l2_format *f)
{
	struct mt6785_seninf_camsv *priv = video_drvdata(file);

#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
	if (vb2_is_busy(&priv->vb2_q))
		return -EBUSY;
#endif

	mt6785_fill_pix_fmt(&f->fmt.pix, f->fmt.pix.width, f->fmt.pix.height,
			    f->fmt.pix.pixelformat);
	priv->pix_fmt = f->fmt.pix;
	return 0;
}

static const struct v4l2_file_operations mt6785_cam_v4l2_fops = {
	.owner = THIS_MODULE,
	.open = v4l2_fh_open,
#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
	.release = vb2_fop_release,
	.poll = vb2_fop_poll,
	.mmap = vb2_fop_mmap,
	.read = vb2_fop_read,
#else
	.release = v4l2_fh_release,
#endif
	.unlocked_ioctl = video_ioctl2,
};

static const struct v4l2_ioctl_ops mt6785_cam_v4l2_ioctl_ops = {
	.vidioc_querycap = mt6785_vidioc_querycap,
	.vidioc_enum_fmt_vid_cap = mt6785_vidioc_enum_fmt,
	.vidioc_g_fmt_vid_cap = mt6785_vidioc_g_fmt,
	.vidioc_try_fmt_vid_cap = mt6785_vidioc_try_fmt,
	.vidioc_s_fmt_vid_cap = mt6785_vidioc_s_fmt,
#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
#endif
};

static int mt6785_cam_v4l2_register(struct mt6785_seninf_camsv *priv)
{
	struct video_device *vdev = &priv->vdev;
	int ret;

	mutex_init(&priv->v4l2_lock);
	mt6785_fill_pix_fmt(&priv->pix_fmt, OV8856_DEF_WIDTH, OV8856_DEF_HEIGHT,
			    V4L2_PIX_FMT_SBGGR10);

	ret = v4l2_device_register(priv->dev, &priv->v4l2_dev);
	if (ret) {
		dev_err(priv->dev, "failed to register v4l2_device: %d\n", ret);
		return ret;
	}
	priv->v4l2_registered = true;

	ret = mt6785_cam_vb2_init(priv);
	if (ret)
		goto err_v4l2_unreg;

	ret = mt6785_cam_async_register(priv);
	if (ret)
		goto err_vb2_release;

	strscpy(vdev->name, MT6785_CAM_DRV_NAME, sizeof(vdev->name));
	vdev->v4l2_dev = &priv->v4l2_dev;
	vdev->fops = &mt6785_cam_v4l2_fops;
	vdev->ioctl_ops = &mt6785_cam_v4l2_ioctl_ops;
	vdev->release = video_device_release_empty;
	vdev->lock = &priv->v4l2_lock;
#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
	vdev->queue = &priv->vb2_q;
	vdev->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
#else
	vdev->device_caps = V4L2_CAP_VIDEO_CAPTURE;
#endif
	video_set_drvdata(vdev, priv);

	ret = video_register_device(vdev, VFL_TYPE_VIDEO, -1);
	if (ret) {
		dev_err(priv->dev, "failed to register video_device: %d\n", ret);
		goto err_async_unreg;
	}
	priv->vdev_registered = true;

	dev_info(priv->dev,
		 "registered V4L2 node /dev/%s (Phase 1j, vb2_dma_contig=%d, v4l2_async=%d)\n",
		 video_device_node_name(vdev),
		 IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG),
		 IS_ENABLED(CONFIG_V4L2_ASYNC));

	return 0;

err_async_unreg:
	mt6785_cam_async_unregister(priv);
err_vb2_release:
	mt6785_cam_vb2_release(priv);
err_v4l2_unreg:
	v4l2_device_unregister(&priv->v4l2_dev);
	priv->v4l2_registered = false;
	return ret;
}

static void mt6785_cam_v4l2_unregister(struct mt6785_seninf_camsv *priv)
{
	if (priv->vdev_registered) {
		video_unregister_device(&priv->vdev);
		priv->vdev_registered = false;
	}

	mt6785_cam_async_unregister(priv);
	mt6785_cam_vb2_release(priv);

	if (priv->v4l2_registered) {
		v4l2_device_unregister(&priv->v4l2_dev);
		priv->v4l2_registered = false;
	}
}

/* --- Optional PM runtime hooks (Phase 1b) --- */

static int mt6785_seninf_camsv_runtime_suspend(struct device *dev)
{
	struct mt6785_seninf_camsv *priv = dev_get_drvdata(dev);

	if (priv)
		mt6785_cam_clks_disable(priv);

	return 0;
}

static int mt6785_seninf_camsv_runtime_resume(struct device *dev)
{
	struct mt6785_seninf_camsv *priv = dev_get_drvdata(dev);

	if (!priv)
		return 0;

	return mt6785_cam_clks_enable(priv);
}

static DEFINE_RUNTIME_DEV_PM_OPS(mt6785_seninf_camsv_pm_ops,
				 mt6785_seninf_camsv_runtime_suspend,
				 mt6785_seninf_camsv_runtime_resume,
				 NULL);

static int mt6785_cam_power_on(struct mt6785_seninf_camsv *priv)
{
	struct device *dev = priv->dev;
	int ret;

	if (dev->pm_domain) {
		pm_runtime_enable(dev);
		ret = pm_runtime_resume_and_get(dev);
		if (ret < 0) {
			dev_err(dev, "pm_runtime_resume_and_get failed: %d\n", ret);
			pm_runtime_disable(dev);
			return ret;
		}
		priv->pm_enabled = true;
		dev_info(dev, "pm_runtime active (power-domain attached)\n");
		return 0;
	}

	dev_info(dev, "no power-domain attached in DT; skipping pm_runtime\n");
	return mt6785_cam_clks_enable(priv);
}

static void mt6785_cam_power_off(struct mt6785_seninf_camsv *priv)
{
	struct device *dev = priv->dev;

	if (priv->pm_enabled) {
		pm_runtime_put_sync(dev);
		pm_runtime_disable(dev);
		priv->pm_enabled = false;
	} else {
		mt6785_cam_clks_disable(priv);
	}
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
#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)
	spin_lock_init(&priv->buf_lock);
	INIT_LIST_HEAD(&priv->queued_list);
	priv->active_buf = NULL;
	priv->streaming = false;
#endif
	mt6785_csi2_init_default_cfg(&priv->csi2_cfg);

	platform_set_drvdata(pdev, priv);

	dev_info(dev, "probe role=%s enable_hw=%d register_v4l2=%d (Phase 1j)\n",
		 priv->role == MT6785_CAM_ROLE_CAMSV ? "camsv" : "seninf",
		 enable_hw, register_v4l2);

	if (!enable_hw && !register_v4l2) {
		dev_info(dev, "safe mode active: skipping MMIO, clocks, power domains, and V4L2\n");
		return 0;
	}

	if (enable_hw) {
		ret = mt6785_cam_clks_get_optional(priv);
		if (ret)
			return ret;

		ret = mt6785_cam_power_on(priv);
		if (ret)
			return ret;

		mt6785_mipi_rx_prepare_stub(priv);
		mt6785_seninf_mux_route_stub(priv);

		ret = mt6785_cam_map_and_dump(priv);
		if (ret) {
			mt6785_cam_power_off(priv);
			return ret;
		}

		priv->irq = platform_get_irq_optional(pdev, 0);
		if (priv->irq > 0) {
			dev_info(dev, "DT IRQ=%d (expected CAMSV1 GIC_SPI %d)\n",
				 priv->irq, MT6785_CAMSV1_IRQ_SPI);
			ret = devm_request_irq(dev, priv->irq,
					       mt6785_camsv1_irq_handler,
					       0, dev_name(dev), priv);
			if (ret) {
				dev_err(dev, "failed to request IRQ %d: %d\n",
					priv->irq, ret);
				mt6785_cam_power_off(priv);
				return ret;
			}
			priv->irq_requested = true;
		}
	}

	if (register_v4l2) {
		ret = mt6785_cam_v4l2_register(priv);
		if (ret) {
			if (priv->irq_requested && priv->irq > 0) {
				devm_free_irq(dev, priv->irq, priv);
				priv->irq_requested = false;
			}
			if (enable_hw)
				mt6785_cam_power_off(priv);
			return ret;
		}
	}

	/*
	 * TODO (Phase 1j / live hardware validation):
	 *   - Confirm CAMSV_FMT_SEL (+0x0514) and IMGO_XSIZE/YSIZE/STRIDE values
	 *     on live hardware alongside SENINF->CAMSV1 mux + MIPI_RX_ANA D-PHY init.
	 *   - Wire IOMMU larb6 (M4U_PORT_CAM_IMGO) and sensor s_stream(1) handoff.
	 */

	return 0;
}

static void mt6785_seninf_camsv_remove(struct platform_device *pdev)
{
	struct mt6785_seninf_camsv *priv = platform_get_drvdata(pdev);

	if (priv) {
		mt6785_cam_v4l2_unregister(priv);
		if (priv->irq_requested && priv->irq > 0) {
			devm_free_irq(&pdev->dev, priv->irq, priv);
			priv->irq_requested = false;
		}
		mt6785_cam_power_off(priv);
	}

	dev_info(&pdev->dev, "removed MT6785 camera Phase 1j driver\n");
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
		.name = MT6785_CAM_DRV_NAME,
		.of_match_table = mt6785_seninf_camsv_of_match,
		.pm = pm_ptr(&mt6785_seninf_camsv_pm_ops),
	},
};

module_platform_driver(mt6785_seninf_camsv_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("begonia-pmos-wifi");
MODULE_DESCRIPTION("MT6785 Camera Phase 1j driver (SENINF/CSI2 + MIPI RX + CAMSV1 MMIO start/stop + v4l2-async + vb2)");
