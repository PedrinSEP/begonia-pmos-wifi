// SPDX-License-Identifier: GPL-2.0-only
/*
 * Safe-probe Phase 1b driver for MT6785 SENINF + MIPI RX ANA + CAMSV1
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
 *   - register_v4l2=0 : NEVER registers v4l2_device or /dev/video* nodes.
 */

#include <linux/clk.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/types.h>
#include <linux/videodev2.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fh.h>
#include <media/v4l2-ioctl.h>

#define MT6785_CAM_DRV_NAME		"mt6785-seninf-camsv"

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
	bool pm_enabled;

	struct mt6785_csi2_cfg csi2_cfg;

	/* Minimal V4L2 skeleton (registered only when register_v4l2=1) */
	struct mutex v4l2_lock;
	struct v4l2_device v4l2_dev;
	struct video_device vdev;
	struct v4l2_pix_format pix_fmt;
	bool v4l2_registered;
	bool vdev_registered;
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

/* --- Minimal V4L2 skeleton (Phase 1b, guarded by register_v4l2=1) --- */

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
	strscpy(cap->card, "MT6785 SENINF/CAMSV1 (Phase 1b)", sizeof(cap->card));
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

	mt6785_fill_pix_fmt(&f->fmt.pix, f->fmt.pix.width, f->fmt.pix.height,
			    f->fmt.pix.pixelformat);
	priv->pix_fmt = f->fmt.pix;
	return 0;
}

static const struct v4l2_file_operations mt6785_cam_v4l2_fops = {
	.owner = THIS_MODULE,
	.open = v4l2_fh_open,
	.release = v4l2_fh_release,
	.unlocked_ioctl = video_ioctl2,
};

static const struct v4l2_ioctl_ops mt6785_cam_v4l2_ioctl_ops = {
	.vidioc_querycap = mt6785_vidioc_querycap,
	.vidioc_enum_fmt_vid_cap = mt6785_vidioc_enum_fmt,
	.vidioc_g_fmt_vid_cap = mt6785_vidioc_g_fmt,
	.vidioc_try_fmt_vid_cap = mt6785_vidioc_try_fmt,
	.vidioc_s_fmt_vid_cap = mt6785_vidioc_s_fmt,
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

	strscpy(vdev->name, MT6785_CAM_DRV_NAME, sizeof(vdev->name));
	vdev->v4l2_dev = &priv->v4l2_dev;
	vdev->fops = &mt6785_cam_v4l2_fops;
	vdev->ioctl_ops = &mt6785_cam_v4l2_ioctl_ops;
	vdev->release = video_device_release_empty;
	vdev->lock = &priv->v4l2_lock;
	vdev->device_caps = V4L2_CAP_VIDEO_CAPTURE;
	video_set_drvdata(vdev, priv);

	ret = video_register_device(vdev, VFL_TYPE_VIDEO, -1);
	if (ret) {
		dev_err(priv->dev, "failed to register video_device: %d\n", ret);
		v4l2_device_unregister(&priv->v4l2_dev);
		priv->v4l2_registered = false;
		return ret;
	}
	priv->vdev_registered = true;

	dev_info(priv->dev, "registered V4L2 skeleton node /dev/%s (Phase 1b, no streaming yet)\n",
		 video_device_node_name(vdev));

	return 0;
}

static void mt6785_cam_v4l2_unregister(struct mt6785_seninf_camsv *priv)
{
	if (priv->vdev_registered) {
		video_unregister_device(&priv->vdev);
		priv->vdev_registered = false;
	}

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
	mt6785_csi2_init_default_cfg(&priv->csi2_cfg);

	platform_set_drvdata(pdev, priv);

	dev_info(dev, "probe role=%s enable_hw=%d register_v4l2=%d (Phase 1b)\n",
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

		priv->irq = platform_get_irq_optional(pdev, 0);
		if (priv->irq > 0)
			dev_info(dev, "DT IRQ=%d (expected CAMSV1 GIC_SPI %d)\n",
				 priv->irq, MT6785_CAMSV1_IRQ_SPI);

		mt6785_mipi_rx_prepare_stub(priv);
		mt6785_seninf_mux_route_stub(priv);

		ret = mt6785_cam_map_and_dump(priv);
		if (ret) {
			mt6785_cam_power_off(priv);
			return ret;
		}
	}

	if (register_v4l2) {
		ret = mt6785_cam_v4l2_register(priv);
		if (ret) {
			if (enable_hw)
				mt6785_cam_power_off(priv);
			return ret;
		}
	}

	/*
	 * TODO (Phase 1c):
	 *   - Register media_device + v4l2_async_notifier to bind ov8856
	 *     ("ovti,ov8856", i2c7 @ 0x10, chip ID 0x00885a @ 0x300a).
	 *   - Enable CONFIG_VIDEOBUF2_DMA_CONTIG and wire vb2_dma_contig +
	 *     IOMMU larb6 (M4U_PORT_CAM_IMGO) for streaming capture.
	 *   - Program CAMSV_TG_SEN_MODE, CAMSV_TG_SEN_GRAB_PXL/LIN,
	 *     CAMSV_IMGO_BASE_ADDR/STRIDE/XSIZE/YSIZE and handle IRQ GIC_SPI 279.
	 */

	return 0;
}

static void mt6785_seninf_camsv_remove(struct platform_device *pdev)
{
	struct mt6785_seninf_camsv *priv = platform_get_drvdata(pdev);

	if (priv) {
		mt6785_cam_v4l2_unregister(priv);
		mt6785_cam_power_off(priv);
	}

	dev_info(&pdev->dev, "removed MT6785 camera Phase 1b driver\n");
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
MODULE_DESCRIPTION("MT6785 Camera Phase 1b driver (SENINF + MIPI RX + CAMSV1 + V4L2 skeleton)");
