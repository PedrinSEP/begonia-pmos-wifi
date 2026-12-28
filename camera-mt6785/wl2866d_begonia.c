// SPDX-License-Identifier: GPL-2.0-only
/*
 * Safe-probe Phase 1h camera LDO sub-PMIC regulator driver (WL2866D / ET5907
 * family) for Xiaomi Redmi Note 8 Pro (xiaomi-begonia, MT6785, kernel 6.16.4).
 *
 * Bus & hardware audit notes (Phase 1h — i2c5 / i2c@11016000):
 *   - CRITICAL: Stock DTBO `subpmic_ldo@64` on `i2c5` (alongside `subpmic@34`
 *     and `subpmic_pmic@1a`) is the MediaTek **MT6360 LDO** sub-device
 *     (`MT6360_PMU_SLAVEID=0x34`, `MT6360_PMIC_SLAVEID=0x1a`,
 *     `MT6360_LDO_SLAVEID=0x64` — handled by `mt6360-core`/`mt6360-regulator`),
 *     NOT a Willsemi WL2866D! NEVER write WL2866D registers to `0x64`.
 *   - Standard Willsemi WL2866D / Etek ET5907 silicon uses 7-bit I2C address
 *     `0x28` (8-bit `0x50` write / `0x51` read):
 *       * WL2866D reg `0x00` (`CHIP_REV`): default `0x00`
 *       * ET5907  reg `0x00` (`CHIPID`)  : default `0x01`
 *   - On xiaomi-begonia stock DT (`cust_mt6785_camera.dtsi`), `ov8856` (`cam2`)
 *     uses `mt_pmic_vcamio_ldo_reg` + GPIO 123 (`cam2_ldo_vcama`/`vcamd`).
 *   - Confirm live `i2cdetect -y -r 5` before binding this driver at `0x28`.
 *
 * Standard WL2866D / ET5907 register map:
 *   - 0x00 : CHIP_ID     (0x00 = WL2866D CHIP_REV, 0x01 = ET5907 CHIPID)
 *   - 0x02 : I_LIMIT     (current limit / discharge control)
 *   - 0x03 : DVDD1_VOUT  (0.600 V + N * 6.0 mV,  0.60V..1.80V; cam 1.05V..1.35V)
 *   - 0x04 : DVDD2_VOUT  (0.600 V + N * 6.0 mV,  0.60V..1.80V; cam 1.05V..1.35V)
 *   - 0x05 : AVDD1_VOUT  (1.200 V + N * 12.5 mV, 1.20V..3.70V; cam 1.80V..3.30V)
 *   - 0x06 : AVDD2_VOUT  (1.200 V + N * 12.5 mV, 1.20V..3.70V; cam 1.80V..3.30V)
 *   - 0x0e : LDO_EN      (BIT(0)=dvdd1, BIT(1)=dvdd2, BIT(2)=avdd1, BIT(3)=avdd2)
 *
 * Safe default:
 *   - enable_hw=0 : Read-only probe (reads CHIP_ID / I_LIMIT / VOUT / LDO_EN
 *                   and logs state to dmesg). Performs ZERO I2C writes and does
 *                   NOT register/enable LDO rails unexpectedly.
 *   - enable_hw=1 : Registers `dvdd1`, `dvdd2`, `avdd1`, `avdd2` regulators
 *                   (refuses to bind/write at 0x64 to protect MT6360 LDO).
 */

#include <linux/bits.h>
#include <linux/i2c.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>

#define WL2866D_DRV_NAME		"wl2866d-begonia"

#define WL2866D_REG_CHIP_ID		0x00
#define WL2866D_REG_I_LIMIT		0x02
#define WL2866D_REG_DVDD1_VOUT		0x03
#define WL2866D_REG_DVDD2_VOUT		0x04
#define WL2866D_REG_AVDD1_VOUT		0x05
#define WL2866D_REG_AVDD2_VOUT		0x06
#define WL2866D_REG_LDO_EN		0x0e
#define WL2866D_MAX_REG			0x0f

/* Verified I2C addresses & CHIP_ID values (reg 0x00) */
#define WL2866D_ADDR_DATASHEET		0x28	/* 7-bit WL2866D/ET5907 (8-bit 0x50/0x51) */
#define WL2866D_ADDR_MT6360_LDO		0x64	/* MT6360_LDO_SLAVEID on begonia i2c5 (NOT WL2866D) */
#define WL2866D_CHIP_ID_WL2866D		0x00	/* WL2866D CHIP_REV default */
#define WL2866D_CHIP_ID_ET5907		0x01	/* ET5907 CHIPID default */

/* DVDD1 / DVDD2: 0.600 V .. 1.800 V in 6 mV steps (covers 1.05 V .. 1.35 V) */
#define WL2866D_DVDD_MIN_UV		600000
#define WL2866D_DVDD_STEP_UV		6000
#define WL2866D_DVDD_N_VOLTAGES		201	/* 0x00 .. 0xc8 -> 1.800 V */

/* AVDD1 / AVDD2: 1.200 V .. 3.700 V in 12.5 mV steps (covers 1.80 V .. 3.30 V) */
#define WL2866D_AVDD_MIN_UV		1200000
#define WL2866D_AVDD_STEP_UV		12500
#define WL2866D_AVDD_N_VOLTAGES		201	/* 0x00 .. 0xc8 -> 3.700 V */

#define WL2866D_LDO_ENABLE_TIME_US	200

enum wl2866d_regulator_id {
	WL2866D_REGULATOR_DVDD1 = 0,
	WL2866D_REGULATOR_DVDD2,
	WL2866D_REGULATOR_AVDD1,
	WL2866D_REGULATOR_AVDD2,
	WL2866D_REGULATOR_MAX,
};

static bool enable_hw;
module_param(enable_hw, bool, 0444);
MODULE_PARM_DESC(enable_hw,
		 "Enable LDO regulator registration and I2C writes (0=safe read-only probe [default], 1=enable rails for consumers)");

static const struct regulator_ops wl2866d_regulator_ops = {
	.list_voltage		= regulator_list_voltage_linear,
	.map_voltage		= regulator_map_voltage_linear,
	.set_voltage_sel	= regulator_set_voltage_sel_regmap,
	.get_voltage_sel	= regulator_get_voltage_sel_regmap,
	.enable			= regulator_enable_regmap,
	.disable		= regulator_disable_regmap,
	.is_enabled		= regulator_is_enabled_regmap,
};

#define WL2866D_DESC(_id, _name, _vreg, _min_uv, _step_uv, _n_volt)	\
	[_id] = {							\
		.name		= _name,				\
		.of_match	= _name,				\
		.regulators_node = "regulators",			\
		.id		= _id,					\
		.type		= REGULATOR_VOLTAGE,			\
		.owner		= THIS_MODULE,				\
		.ops		= &wl2866d_regulator_ops,		\
		.min_uV		= _min_uv,				\
		.uV_step	= _step_uv,				\
		.n_voltages	= _n_volt,				\
		.vsel_reg	= _vreg,				\
		.vsel_mask	= 0xff,					\
		.enable_reg	= WL2866D_REG_LDO_EN,			\
		.enable_mask	= BIT(_id),				\
		.enable_time	= WL2866D_LDO_ENABLE_TIME_US,		\
	}

static const struct regulator_desc wl2866d_regulators[WL2866D_REGULATOR_MAX] = {
	WL2866D_DESC(WL2866D_REGULATOR_DVDD1, "dvdd1", WL2866D_REG_DVDD1_VOUT,
		     WL2866D_DVDD_MIN_UV, WL2866D_DVDD_STEP_UV,
		     WL2866D_DVDD_N_VOLTAGES),
	WL2866D_DESC(WL2866D_REGULATOR_DVDD2, "dvdd2", WL2866D_REG_DVDD2_VOUT,
		     WL2866D_DVDD_MIN_UV, WL2866D_DVDD_STEP_UV,
		     WL2866D_DVDD_N_VOLTAGES),
	WL2866D_DESC(WL2866D_REGULATOR_AVDD1, "avdd1", WL2866D_REG_AVDD1_VOUT,
		     WL2866D_AVDD_MIN_UV, WL2866D_AVDD_STEP_UV,
		     WL2866D_AVDD_N_VOLTAGES),
	WL2866D_DESC(WL2866D_REGULATOR_AVDD2, "avdd2", WL2866D_REG_AVDD2_VOUT,
		     WL2866D_AVDD_MIN_UV, WL2866D_AVDD_STEP_UV,
		     WL2866D_AVDD_N_VOLTAGES),
};

static const struct regmap_config wl2866d_regmap_config = {
	.reg_bits	= 8,
	.val_bits	= 8,
	.max_register	= WL2866D_MAX_REG,
};

static int wl2866d_i2c_probe(struct i2c_client *i2c)
{
	struct device *dev = &i2c->dev;
	struct regulator_config config = { };
	struct regulator_dev *rdev;
	struct regmap *regmap;
	unsigned int chip_id = 0, i_limit = 0, ldo_en = 0;
	unsigned int dvdd1 = 0, dvdd2 = 0, avdd1 = 0, avdd2 = 0;
	int i, ret;

	regmap = devm_regmap_init_i2c(i2c, &wl2866d_regmap_config);
	if (IS_ERR(regmap))
		return dev_err_probe(dev, PTR_ERR(regmap),
				     "failed to initialize I2C regmap\n");

	ret = regmap_read(regmap, WL2866D_REG_CHIP_ID, &chip_id);
	if (ret)
		return dev_err_probe(dev, ret,
				     "failed to read CHIP_ID (0x00) at i2c addr 0x%02x (WL2866D/ET5907 expects 0x%02x)\n",
				     i2c->addr, WL2866D_ADDR_DATASHEET);

	/* Best-effort read-only snapshot of current sub-PMIC state */
	(void)regmap_read(regmap, WL2866D_REG_I_LIMIT, &i_limit);
	(void)regmap_read(regmap, WL2866D_REG_DVDD1_VOUT, &dvdd1);
	(void)regmap_read(regmap, WL2866D_REG_DVDD2_VOUT, &dvdd2);
	(void)regmap_read(regmap, WL2866D_REG_AVDD1_VOUT, &avdd1);
	(void)regmap_read(regmap, WL2866D_REG_AVDD2_VOUT, &avdd2);
	(void)regmap_read(regmap, WL2866D_REG_LDO_EN, &ldo_en);

	dev_info(dev,
		 "probed i2c addr=0x%02x chip_id=0x%02x i_limit=0x%02x ldo_en=0x%02x vout=[0x%02x 0x%02x 0x%02x 0x%02x]\n",
		 i2c->addr, chip_id, i_limit, ldo_en,
		 dvdd1, dvdd2, avdd1, avdd2);

	if (i2c->addr == WL2866D_ADDR_MT6360_LDO) {
		dev_warn(dev,
			 "addr 0x%02x on xiaomi-begonia i2c5 is MT6360 LDO (mt6360-regulator), NOT WL2866D (0x%02x)\n",
			 i2c->addr, WL2866D_ADDR_DATASHEET);
		if (enable_hw)
			return -ENODEV;
	} else if (i2c->addr != WL2866D_ADDR_DATASHEET) {
		dev_warn(dev,
			 "unexpected i2c addr 0x%02x (expected 0x%02x for WL2866D/ET5907)\n",
			 i2c->addr, WL2866D_ADDR_DATASHEET);
	}

	if (chip_id != WL2866D_CHIP_ID_WL2866D &&
	    chip_id != WL2866D_CHIP_ID_ET5907)
		dev_warn(dev,
			 "unexpected chip_id=0x%02x (expected 0x%02x WL2866D or 0x%02x ET5907)\n",
			 chip_id, WL2866D_CHIP_ID_WL2866D,
			 WL2866D_CHIP_ID_ET5907);

	if (!enable_hw) {
		dev_info(dev,
			 "safe-probe mode (enable_hw=0): read-only probe complete; LDO rails NOT registered/enabled (addr=0x%02x chip_id=0x%02x)\n",
			 i2c->addr, chip_id);
		return 0;
	}

	config.dev = dev;
	config.regmap = regmap;

	for (i = 0; i < ARRAY_SIZE(wl2866d_regulators); i++) {
		rdev = devm_regulator_register(dev, &wl2866d_regulators[i],
					       &config);
		if (IS_ERR(rdev))
			return dev_err_probe(dev, PTR_ERR(rdev),
					     "failed to register regulator %s\n",
					     wl2866d_regulators[i].name);
	}

	dev_info(dev,
		 "registered %zu camera LDO regulators (dvdd1, dvdd2, avdd1, avdd2) at addr 0x%02x\n",
		 ARRAY_SIZE(wl2866d_regulators), i2c->addr);

	return 0;
}

static const struct of_device_id wl2866d_of_match[] = {
	{ .compatible = "willsemi,wl2866d" },
	{ .compatible = "etek,et5907" },
	{ .compatible = "mediatek,subpmic_ldo" },
	{ }
};
MODULE_DEVICE_TABLE(of, wl2866d_of_match);

static const struct i2c_device_id wl2866d_i2c_id[] = {
	{ "wl2866d" },
	{ "et5907" },
	{ "subpmic_ldo" },
	{ }
};
MODULE_DEVICE_TABLE(i2c, wl2866d_i2c_id);

static struct i2c_driver wl2866d_regulator_driver = {
	.driver = {
		.name		= WL2866D_DRV_NAME,
		.of_match_table	= wl2866d_of_match,
	},
	.probe		= wl2866d_i2c_probe,
	.id_table	= wl2866d_i2c_id,
};
module_i2c_driver(wl2866d_regulator_driver);

MODULE_DESCRIPTION("Safe-probe WL2866D / ET5907 camera LDO sub-PMIC regulator driver for xiaomi-begonia");
MODULE_AUTHOR("xiaomi-begonia postmarketOS bring-up");
MODULE_LICENSE("GPL");
