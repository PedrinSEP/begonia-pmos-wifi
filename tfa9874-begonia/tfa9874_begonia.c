// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal native ASoC codec driver for NXP TFA9874 SmartPA on
 * Xiaomi Redmi Note 8 Pro (xiaomi-begonia).
 *
 * Downstream DT reference (xiaomi-begonia-dev mt6785.dts):
 *   &i2c6 (0x11005000) {
 *       tfa98xx: tfa98xx@34 {
 *           compatible = "mediatek,speaker_amp";
 *           reg = <0x34>;
 *           reset-gpio = <&pio 24 0>;
 *           irq-gpio   = <&pio 69 0>;
 *       };
 *   };
 *
 * Connects to MT6785 AFE I2S3 (playback) / I2S0 (VI feedback).
 * Uses the exact TFA9874 unlock and analog/DC-DC init sequence from
 * tfa_init.c (revs 0x0a74 / 0x0b74 / 0x0c74) so basic I2S Class-D output
 * can be driven cleanly without needing the proprietary DSP container.
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/regmap.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/driver.h>
#include <linux/gpio/machine.h>
#include <linux/of.h>
#include <linux/workqueue.h>
#include <sound/soc.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>

#define TFA9874_REG_SYS_CONTROL0	0x00
#define TFA9874_REG_SYS_CONTROL1	0x01
#define TFA9874_REG_SYS_CONTROL2	0x02
#define TFA9874_REG_REV			0x03
#define TFA9874_REG_STATUS_FLAGS0	0x10
#define TFA9874_REG_STATUS_FLAGS1	0x11
#define TFA9874_REG_KEY1_PROTECT	0x0f
#define TFA9874_REG_KEY2_PROTECT	0xa0
#define TFA9874_REG_MTPKEY2_LOCK	0xfb

#define TFA9874_SYSCTRL0_PWDN		BIT(0)
#define TFA9874_SYSCTRL0_I2CR		BIT(1)
#define TFA9874_SYSCTRL0_AMPE		BIT(3)
#define TFA9874_SYSCTRL0_DCA		BIT(4)
#define TFA9874_SYSCTRL1_MANSCONF	BIT(2)

static int i2c_bus = -1;
module_param(i2c_bus, int, 0444);
MODULE_PARM_DESC(i2c_bus, "Optional I2C adapter number to bind 0x34 directly (-1 = DT only)");

static unsigned int i2c_addr = 0x34;
module_param(i2c_addr, uint, 0444);
MODULE_PARM_DESC(i2c_addr, "TFA9874 I2C address (default: 0x34)");

static unsigned int reset_pin = 24;
module_param(reset_pin, uint, 0444);
MODULE_PARM_DESC(reset_pin, "MT6785 pinctrl GPIO for TFA9874 reset (default: 24)");

static bool always_on = true;
module_param(always_on, bool, 0644);
MODULE_PARM_DESC(always_on, "Keep TFA9874 unmuted after probe for standalone AFE playback (default: true)");

struct tfa9874_priv {
	struct regmap *regmap;
	struct device *dev;
	struct gpio_device *gdev;
	struct gpio_desc *rst_desc;
	struct delayed_work keepalive_work;
	u16 rev;
};

static void tfa9874_keepalive_fn(struct work_struct *work)
{
	struct tfa9874_priv *tfa = container_of(to_delayed_work(work),
						struct tfa9874_priv,
						keepalive_work);
	unsigned int sc0 = 0, sc1 = 0;

	if (always_on) {
		if (!regmap_read(tfa->regmap, TFA9874_REG_SYS_CONTROL0, &sc0) &&
		    !regmap_read(tfa->regmap, TFA9874_REG_SYS_CONTROL1, &sc1)) {
			if ((sc0 & (TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_DCA |
				    TFA9874_SYSCTRL0_PWDN)) !=
			    (TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_DCA) ||
			    !(sc1 & TFA9874_SYSCTRL1_MANSCONF)) {
				regmap_write(tfa->regmap, TFA9874_REG_SYS_CONTROL1,
					     TFA9874_SYSCTRL1_MANSCONF);
				regmap_write(tfa->regmap, TFA9874_REG_SYS_CONTROL0,
					     TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_DCA);
			}
		}
	}

	schedule_delayed_work(&tfa->keepalive_work, msecs_to_jiffies(1000));
}

static struct i2c_client *g_auto_client;

static const struct regmap_config tfa9874_regmap_config = {
	.reg_bits = 8,
	.val_bits = 16,
	.val_format_endian = REGMAP_ENDIAN_BIG,
	.max_register = 0xff,
	.cache_type = REGCACHE_NONE,
};

static void tfa9874_hw_reset(struct tfa9874_priv *tfa)
{
	if (!tfa->rst_desc)
		return;

	gpiod_set_value_cansleep(tfa->rst_desc, 1);
	msleep(2);
	gpiod_set_value_cansleep(tfa->rst_desc, 0);
	msleep(5);
}

static int tfa9874_unlock_regs(struct tfa9874_priv *tfa)
{
	unsigned int val = 0;
	int ret;

	ret = regmap_write(tfa->regmap, TFA9874_REG_KEY1_PROTECT, 0x5a6b);
	if (ret)
		return ret;

	ret = regmap_read(tfa->regmap, TFA9874_REG_MTPKEY2_LOCK, &val);
	if (ret)
		return ret;

	return regmap_write(tfa->regmap, TFA9874_REG_KEY2_PROTECT, val ^ 0x005a);
}

static int tfa9874_bf_write(struct tfa9874_priv *tfa, u8 reg, u8 hi, u8 lo, u16 val)
{
	u16 mask = ((1U << (hi - lo + 1)) - 1U) << lo;

	return regmap_update_bits(tfa->regmap, reg, mask, (val << lo) & mask);
}

static int tfa9874_apply_init(struct tfa9874_priv *tfa)
{
	/* Exact factory bitfield sequence from begonia /vendor/firmware/tfa98xx.cnt */
	static const struct {
		u8 reg, hi, lo;
		u16 val;
	} cnt_seq[] = {
		{ 0x20, 15, 12, 0x2 }, { 0x21, 8, 4, 0x1f }, { 0x22, 6, 2, 0x17 },
		{ 0x21, 3, 0, 0x1 },   { 0x23, 3, 3, 0x1 },  { 0x23, 4, 4, 0x1 },
		{ 0x26, 15, 12, 0x1 }, { 0x27, 3, 0, 0x0 },  { 0x68, 2, 0, 0x2 },
		{ 0x26, 3, 0, 0x0 },   { 0x26, 7, 4, 0x1 },  { 0x23, 1, 1, 0x0 },
		{ 0x61, 9, 6, 0x4 },   { 0x61, 5, 2, 0xf },  { 0x68, 4, 3, 0x1 },
		{ 0x68, 6, 5, 0x2 },   { 0x02, 10, 5, 0x16 },{ 0x52, 12, 5, 0xbe },
		{ 0x64, 15, 14, 0x2 }, { 0x53, 5, 5, 0x1 },  { 0x56, 9, 9, 0x0 },
		{ 0x6f, 2, 0, 0x5 },   { 0x6f, 9, 7, 0x1 },  { 0x70, 8, 7, 0x3 },
		{ 0x74, 3, 3, 0x1 },   { 0x74, 13, 9, 0x8 }, { 0x75, 15, 15, 0x1 },
		{ 0x74, 15, 15, 0x0 }, { 0x80, 1, 0, 0x0 },  { 0x83, 5, 0, 0x19 },
		{ 0x83, 10, 6, 0x1e }, { 0x84, 8, 5, 0x4 },  { 0x51, 5, 5, 0x0 },
		{ 0x58, 8, 4, 0x1 },   { 0x6f, 5, 5, 0x1 },  { 0x85, 1, 1, 0x1 },
		{ 0x85, 3, 3, 0x0 },   { 0x85, 4, 4, 0x0 },  { 0x88, 1, 0, 0x2 },
		{ 0x84, 4, 4, 0x0 },   { 0xc4, 13, 13, 0x0 },{ 0xb0, 5, 5, 0x0 },
		{ 0x70, 6, 3, 0xc },   { 0x74, 8, 4, 0xa },  { 0x75, 7, 3, 0x6 },
		{ 0x75, 12, 8, 0x10 }, { 0x76, 8, 3, 0x1e }, { 0x76, 14, 9, 0x3f },
		/* 'speaker' profile */
		{ 0x00, 4, 4, 0x1 },   { 0x70, 9, 9, 0x1 },  { 0x64, 15, 14, 0x2 },
		{ 0x62, 15, 14, 0x0 }, { 0x02, 3, 0, 0x8 },
	};
	int i, ret;

	/* Soft reset */
	ret = regmap_write(tfa->regmap, TFA9874_REG_SYS_CONTROL0,
			   TFA9874_SYSCTRL0_I2CR | TFA9874_SYSCTRL0_PWDN);
	if (ret)
		return ret;
	msleep(5);

	ret = tfa9874_unlock_regs(tfa);
	if (ret)
		return ret;
	regmap_write(tfa->regmap, 0xa1, 0x005a);

	for (i = 0; i < ARRAY_SIZE(cnt_seq); i++)
		tfa9874_bf_write(tfa, cnt_seq[i].reg, cnt_seq[i].hi,
				 cnt_seq[i].lo, cnt_seq[i].val);

	/* Mark manager configured */
	regmap_write(tfa->regmap, TFA9874_REG_SYS_CONTROL1,
		     TFA9874_SYSCTRL1_MANSCONF);

	if (always_on)
		regmap_write(tfa->regmap, TFA9874_REG_SYS_CONTROL0,
			     TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_DCA);
	return 0;
}

static int tfa9874_dai_mute(struct snd_soc_dai *dai, int mute, int direction)
{
	struct tfa9874_priv *tfa = snd_soc_component_get_drvdata(dai->component);

	if (mute) {
		regmap_update_bits(tfa->regmap, TFA9874_REG_SYS_CONTROL0,
				   TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_PWDN,
				   TFA9874_SYSCTRL0_PWDN);
	} else {
		regmap_update_bits(tfa->regmap, TFA9874_REG_SYS_CONTROL0,
				   TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_DCA |
				   TFA9874_SYSCTRL0_PWDN,
				   TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_DCA);
	}

	return 0;
}

static int tfa9874_dai_hw_params(struct snd_pcm_substream *substream,
				 struct snd_pcm_hw_params *params,
				 struct snd_soc_dai *dai)
{
	/* Hardware auto-locks to I2S BCK/LRCK at 48 kHz / 44.1 kHz */
	return 0;
}

static const struct snd_soc_dai_ops tfa9874_dai_ops = {
	.hw_params = tfa9874_dai_hw_params,
	.mute_stream = tfa9874_dai_mute,
};

static struct snd_soc_dai_driver tfa9874_dai = {
	.name = "tfa9874-hifi",
	.playback = {
		.stream_name = "Speaker Playback",
		.channels_min = 1,
		.channels_max = 2,
		.rates = SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000,
		.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S24_LE |
			   SNDRV_PCM_FMTBIT_S32_LE,
	},
	.ops = &tfa9874_dai_ops,
};

static const struct snd_soc_component_driver tfa9874_component_driver = {
	.name = "tfa9874-begonia",
	.idle_bias_on = 1,
	.use_pmdown_time = 1,
	.endianness = 1,
};

static int tfa9874_claim_reset_gpio(struct tfa9874_priv *tfa)
{
	struct device_node *pio_np;
	struct gpio_chip *gc;

	pio_np = of_find_compatible_node(NULL, NULL, "mediatek,mt6785-pinctrl");
	if (!pio_np)
		return -ENODEV;

	tfa->gdev = gpio_device_find_by_fwnode(of_fwnode_handle(pio_np));
	of_node_put(pio_np);
	if (!tfa->gdev)
		return -ENODEV;

	gc = gpio_device_get_chip(tfa->gdev);
	if (!gc) {
		gpio_device_put(tfa->gdev);
		tfa->gdev = NULL;
		return -ENODEV;
	}

	tfa->rst_desc = gpiochip_request_own_desc(gc, reset_pin, "tfa9874_rst",
						  GPIO_ACTIVE_HIGH,
						  GPIOD_OUT_LOW);
	if (IS_ERR(tfa->rst_desc)) {
		dev_warn(tfa->dev, "could not claim reset GPIO %u (%ld)\n",
			 reset_pin, PTR_ERR(tfa->rst_desc));
		tfa->rst_desc = NULL;
		gpio_device_put(tfa->gdev);
		tfa->gdev = NULL;
		return -EBUSY;
	}

	return 0;
}

static int tfa9874_i2c_probe(struct i2c_client *client)
{
	struct tfa9874_priv *tfa;
	unsigned int rev = 0;
	int ret;

	tfa = devm_kzalloc(&client->dev, sizeof(*tfa), GFP_KERNEL);
	if (!tfa)
		return -ENOMEM;

	tfa->dev = &client->dev;
	tfa->regmap = devm_regmap_init_i2c(client, &tfa9874_regmap_config);
	if (IS_ERR(tfa->regmap))
		return PTR_ERR(tfa->regmap);

	i2c_set_clientdata(client, tfa);

	tfa9874_claim_reset_gpio(tfa);
	tfa9874_hw_reset(tfa);

	ret = regmap_read(tfa->regmap, TFA9874_REG_REV, &rev);
	if (ret) {
		dev_err(&client->dev, "failed to read REV register: %d\n", ret);
		goto err_gpio;
	}

	tfa->rev = rev;
	dev_info(&client->dev, "detected NXP TFA98xx REV=0x%04x\n", rev);

	if ((rev & 0x00ff) != 0x0074)
		dev_warn(&client->dev, "unexpected chip ID (expected *74)\n");

	ret = tfa9874_apply_init(tfa);
	if (ret) {
		dev_err(&client->dev, "init sequence failed: %d\n", ret);
		goto err_gpio;
	}

	ret = devm_snd_soc_register_component(&client->dev,
					      &tfa9874_component_driver,
					      &tfa9874_dai, 1);
	if (ret) {
		dev_err(&client->dev, "ASoC component register failed: %d\n", ret);
		goto err_gpio;
	}

	INIT_DELAYED_WORK(&tfa->keepalive_work, tfa9874_keepalive_fn);
	schedule_delayed_work(&tfa->keepalive_work, msecs_to_jiffies(1000));

	dev_info(&client->dev, "TFA9874 SmartPA registered successfully\n");
	return 0;

err_gpio:
	if (tfa->rst_desc) {
		gpiochip_free_own_desc(tfa->rst_desc);
		tfa->rst_desc = NULL;
	}
	if (tfa->gdev) {
		gpio_device_put(tfa->gdev);
		tfa->gdev = NULL;
	}
	return ret;
}

static void tfa9874_i2c_remove(struct i2c_client *client)
{
	struct tfa9874_priv *tfa = i2c_get_clientdata(client);

	cancel_delayed_work_sync(&tfa->keepalive_work);

	regmap_update_bits(tfa->regmap, TFA9874_REG_SYS_CONTROL0,
			   TFA9874_SYSCTRL0_AMPE | TFA9874_SYSCTRL0_PWDN,
			   TFA9874_SYSCTRL0_PWDN);

	if (tfa->rst_desc)
		gpiochip_free_own_desc(tfa->rst_desc);
	if (tfa->gdev)
		gpio_device_put(tfa->gdev);
}

static const struct of_device_id tfa9874_of_match[] = {
	{ .compatible = "nxp,tfa9874" },
	{ .compatible = "mediatek,speaker_amp" },
	{ }
};
MODULE_DEVICE_TABLE(of, tfa9874_of_match);

static const struct i2c_device_id tfa9874_i2c_id[] = {
	{ "tfa9874", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, tfa9874_i2c_id);

static struct i2c_driver tfa9874_i2c_driver = {
	.driver = {
		.name = "tfa9874-begonia",
		.of_match_table = tfa9874_of_match,
	},
	.probe = tfa9874_i2c_probe,
	.remove = tfa9874_i2c_remove,
	.id_table = tfa9874_i2c_id,
};

static int __init tfa9874_begonia_init(void)
{
	int ret;

	ret = i2c_add_driver(&tfa9874_i2c_driver);
	if (ret)
		return ret;

	if (i2c_bus >= 0) {
		struct i2c_adapter *adap = i2c_get_adapter(i2c_bus);

		if (adap) {
			struct i2c_board_info info = {
				I2C_BOARD_INFO("tfa9874", i2c_addr),
			};
			g_auto_client = i2c_new_client_device(adap, &info);
			if (IS_ERR(g_auto_client)) {
				pr_warn("tfa9874: failed to instantiate i2c-%d@0x%02x (%ld)\n",
					i2c_bus, i2c_addr, PTR_ERR(g_auto_client));
				g_auto_client = NULL;
			}
			i2c_put_adapter(adap);
		} else {
			pr_warn("tfa9874: i2c adapter %d not found\n", i2c_bus);
		}
	}

	return 0;
}

static void __exit tfa9874_begonia_exit(void)
{
	if (g_auto_client)
		i2c_unregister_device(g_auto_client);
	i2c_del_driver(&tfa9874_i2c_driver);
}

module_init(tfa9874_begonia_init);
module_exit(tfa9874_begonia_exit);

MODULE_AUTHOR("PedrinSEP / Antigravity");
MODULE_DESCRIPTION("Minimal NXP TFA9874 SmartPA ASoC driver for Xiaomi Redmi Note 8 Pro (begonia)");
MODULE_LICENSE("GPL");
