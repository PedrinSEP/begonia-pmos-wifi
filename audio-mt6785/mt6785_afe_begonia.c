// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal native ALSA PCM/AFE driver for MediaTek MT6785 (xiaomi-begonia).
 *
 * Exposes DL1 stereo playback over the MT6785 Audio Front-End (0x11210000,
 * GIC_SPI 184) routed to both I2S3 (TFA9874 SmartPA speaker) and ADDA
 * (MT6359 codec headphone/earpiece).
 *
 * Safety:
 *   Default parameter enable_hw=0 only resolves clocks/IRQ and logs readiness
 *   without touching AFE MMIO registers (preventing SError if SCP_SYS_AUDIO
 *   power domain is not yet active). Pass enable_hw=1 after verifying the
 *   power domain / DTS patch is active, or bind via DT with power-domains.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/irqdomain.h>
#include <linux/interrupt.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/io.h>
#include <linux/dma-mapping.h>
#include <linux/pm_runtime.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/initval.h>

#include "mt6785_reg.h"

static bool enable_hw;
module_param(enable_hw, bool, 0444);
MODULE_PARM_DESC(enable_hw, "Enable AFE MMIO/DMA access (default: false for safe probe)");

static bool route_i2s3 = true;
module_param(route_i2s3, bool, 0644);
MODULE_PARM_DESC(route_i2s3, "Route DL1 to I2S3 (TFA9874 speaker, default: true)");

static bool route_adda = true;
module_param(route_adda, bool, 0644);
MODULE_PARM_DESC(route_adda, "Route DL1 to ADDA (MT6359 codec, default: true)");

struct mt6785_afe_card {
	struct device *dev;
	struct snd_card *card;
	struct snd_pcm *pcm;
	struct snd_pcm_substream *substream;
	void __iomem *base;
	int irq;
	bool hw_enabled;
	bool running;

	struct clk *clk_infra_aud;
	struct clk *clk_infra_26m;
	struct clk *clk_top_aud;
	struct clk *clk_top_intbus;
	struct clk *clk_aud_afe;
	struct clk *clk_aud_dac;
	struct clk *clk_aud_i2s3;

	spinlock_t lock;
};

static struct platform_device *g_pdev;

static unsigned int rate_to_afe_fs(unsigned int rate)
{
	switch (rate) {
	case 8000:   return MTK_AFE_RATE_8K;
	case 11025:  return MTK_AFE_RATE_11K;
	case 12000:  return MTK_AFE_RATE_12K;
	case 16000:  return MTK_AFE_RATE_16K;
	case 22050:  return MTK_AFE_RATE_22K;
	case 24000:  return MTK_AFE_RATE_24K;
	case 32000:  return MTK_AFE_RATE_32K;
	case 44100:  return MTK_AFE_RATE_44K;
	case 48000:  return MTK_AFE_RATE_48K;
	case 88200:  return MTK_AFE_RATE_88K;
	case 96000:  return MTK_AFE_RATE_96K;
	case 176400: return MTK_AFE_RATE_176K;
	case 192000: return MTK_AFE_RATE_192K;
	default:     return MTK_AFE_RATE_48K;
	}
}

static unsigned int rate_to_adda_fs(unsigned int rate)
{
	switch (rate) {
	case 8000:   return MTK_AFE_ADDA_DL_RATE_8K;
	case 11025:  return MTK_AFE_ADDA_DL_RATE_11K;
	case 12000:  return MTK_AFE_ADDA_DL_RATE_12K;
	case 16000:  return MTK_AFE_ADDA_DL_RATE_16K;
	case 22050:  return MTK_AFE_ADDA_DL_RATE_22K;
	case 24000:  return MTK_AFE_ADDA_DL_RATE_24K;
	case 32000:  return MTK_AFE_ADDA_DL_RATE_32K;
	case 44100:  return MTK_AFE_ADDA_DL_RATE_44K;
	case 48000:  return MTK_AFE_ADDA_DL_RATE_48K;
	case 96000:  return MTK_AFE_ADDA_DL_RATE_96K;
	case 192000: return MTK_AFE_ADDA_DL_RATE_192K;
	default:     return MTK_AFE_ADDA_DL_RATE_48K;
	}
}

static struct clk *get_of_clk_id(const char *compat, unsigned int id)
{
	struct device_node *np;
	struct of_phandle_args args;
	struct clk *clk;

	np = of_find_compatible_node(NULL, NULL, compat);
	if (!np)
		return ERR_PTR(-ENODEV);

	memset(&args, 0, sizeof(args));
	args.np = np;
	args.args_count = 1;
	args.args[0] = id;
	clk = of_clk_get_from_provider(&args);
	of_node_put(np);
	return clk;
}

static inline void afe_update_bits(struct mt6785_afe_card *afe,
				   u32 reg, u32 mask, u32 val)
{
	u32 tmp = readl(afe->base + reg);

	tmp = (tmp & ~mask) | (val & mask);
	writel(tmp, afe->base + reg);
}

static int afe_enable_clocks(struct mt6785_afe_card *afe)
{
	int ret;

	ret = clk_prepare_enable(afe->clk_infra_aud);
	if (ret) return ret;
	ret = clk_prepare_enable(afe->clk_infra_26m);
	if (ret) goto err_infra_26m;
	ret = clk_prepare_enable(afe->clk_top_aud);
	if (ret) goto err_top_aud;
	ret = clk_prepare_enable(afe->clk_top_intbus);
	if (ret) goto err_top_intbus;
	ret = clk_prepare_enable(afe->clk_aud_afe);
	if (ret) goto err_aud_afe;
	ret = clk_prepare_enable(afe->clk_aud_dac);
	if (ret) goto err_aud_dac;
	ret = clk_prepare_enable(afe->clk_aud_i2s3);
	if (ret) goto err_aud_i2s3;

	return 0;

err_aud_i2s3:
	clk_disable_unprepare(afe->clk_aud_dac);
err_aud_dac:
	clk_disable_unprepare(afe->clk_aud_afe);
err_aud_afe:
	clk_disable_unprepare(afe->clk_top_intbus);
err_top_intbus:
	clk_disable_unprepare(afe->clk_top_aud);
err_top_aud:
	clk_disable_unprepare(afe->clk_infra_26m);
err_infra_26m:
	clk_disable_unprepare(afe->clk_infra_aud);
	return ret;
}

static void afe_disable_clocks(struct mt6785_afe_card *afe)
{
	clk_disable_unprepare(afe->clk_aud_i2s3);
	clk_disable_unprepare(afe->clk_aud_dac);
	clk_disable_unprepare(afe->clk_aud_afe);
	clk_disable_unprepare(afe->clk_top_intbus);
	clk_disable_unprepare(afe->clk_top_aud);
	clk_disable_unprepare(afe->clk_infra_26m);
	clk_disable_unprepare(afe->clk_infra_aud);
}

static const struct snd_pcm_hardware mt6785_pcm_hw = {
	.info = SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_MMAP_VALID |
		SNDRV_PCM_INFO_INTERLEAVED |
		SNDRV_PCM_INFO_BLOCK_TRANSFER,
	.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S32_LE,
	.rates = SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000,
	.rate_min = 44100,
	.rate_max = 48000,
	.channels_min = 2,
	.channels_max = 2,
	.buffer_bytes_max = 256 * 1024,
	.period_bytes_min = 1024,
	.period_bytes_max = 64 * 1024,
	.periods_min = 2,
	.periods_max = 64,
};

static irqreturn_t mt6785_afe_irq_handler(int irq, void *dev_id)
{
	struct mt6785_afe_card *afe = dev_id;
	u32 status;

	if (!afe->hw_enabled)
		return IRQ_NONE;

	status = readl(afe->base + AFE_IRQ_MCU_STATUS);
	if (!(status & BIT(0)))
		return IRQ_NONE;

	writel(BIT(0), afe->base + AFE_IRQ_MCU_CLR);

	if (afe->running && afe->substream)
		snd_pcm_period_elapsed(afe->substream);

	return IRQ_HANDLED;
}

static int mt6785_pcm_open(struct snd_pcm_substream *substream)
{
	struct mt6785_afe_card *afe = snd_pcm_substream_chip(substream);

	substream->runtime->hw = mt6785_pcm_hw;
	afe->substream = substream;
	return 0;
}

static int mt6785_pcm_close(struct snd_pcm_substream *substream)
{
	struct mt6785_afe_card *afe = snd_pcm_substream_chip(substream);

	afe->substream = NULL;
	return 0;
}

static int mt6785_pcm_prepare(struct snd_pcm_substream *substream)
{
	struct mt6785_afe_card *afe = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *rt = substream->runtime;
	u32 fs = rate_to_afe_fs(rt->rate);
	u32 wlen = (snd_pcm_format_width(rt->format) > 16) ? 1 : 0;
	dma_addr_t base = rt->dma_addr;
	dma_addr_t end = base + snd_pcm_lib_buffer_bytes(substream) - 1;
	u32 con0;

	if (!afe->hw_enabled)
		return 0;

	/* Program DL1 DMA ring buffer (34-bit aware) */
	writel(lower_32_bits(base), afe->base + AFE_DL1_BASE);
	writel(upper_32_bits(base), afe->base + AFE_DL1_BASE_MSB);
	writel(lower_32_bits(end), afe->base + AFE_DL1_END);
	writel(upper_32_bits(end), afe->base + AFE_DL1_END_MSB);

	con0 = (fs << DL1_MODE_SFT) |
	       (0x3 << DL1_MINLEN_SFT) |
	       (0x3 << DL1_PBUF_SIZE_SFT) |
	       (1 << DL1_NORMAL_MODE_SFT) |
	       (wlen ? (1 << DL1_HD_MODE_SFT) : 0);
	writel(con0, afe->base + AFE_DL1_CON0);

	/* Route DL1 -> I2S3 (TFA9874 speaker) */
	if (route_i2s3) {
		u32 i2s3 = (fs << I2S4_OUT_MODE_SFT) |
			   (1 << I2S4_FMT_SFT) |
			   (wlen << I2S4_WLEN_SFT) |
			   (wlen << I2S4_HD_EN_SFT);
		writel(i2s3, afe->base + AFE_I2S_CON3);
		afe_update_bits(afe, AFE_CONN0, BIT(I_DL1_CH1), BIT(I_DL1_CH1));
		afe_update_bits(afe, AFE_CONN1, BIT(I_DL1_CH2), BIT(I_DL1_CH2));
	}

	/* Route DL1 -> ADDA (MT6359 codec) */
	if (route_adda) {
		u32 adda_con0 = (rate_to_adda_fs(rt->rate) << DL_2_INPUT_MODE_CTL_SFT) |
				(0x3 << DL_2_OUTPUT_SEL_CTL_SFT) |
				BIT(DL_2_MUTE_CH1_OFF_CTL_PRE_SFT) |
				BIT(DL_2_MUTE_CH2_OFF_CTL_PRE_SFT) |
				BIT(DL_2_GAIN_ON_CTL_PRE_SFT);
		writel(0, afe->base + AFE_ADDA_PREDIS_CON0);
		writel(0, afe->base + AFE_ADDA_PREDIS_CON1);
		writel(adda_con0, afe->base + AFE_ADDA_DL_SRC2_CON0);
		writel(0xf74f << DL_2_GAIN_CTL_PRE_SFT,
		       afe->base + AFE_ADDA_DL_SRC2_CON1);
		afe_update_bits(afe, AFE_CONN3, BIT(I_DL1_CH1), BIT(I_DL1_CH1));
		afe_update_bits(afe, AFE_CONN4, BIT(I_DL1_CH2), BIT(I_DL1_CH2));
	}

	/* Configure IRQ0 period counter */
	writel(rt->period_size, afe->base + AFE_IRQ_MCU_CNT0);
	afe_update_bits(afe, AFE_IRQ_MCU_CON1, 0xf << IRQ0_MCU_MODE_SFT,
			fs << IRQ0_MCU_MODE_SFT);
	afe_update_bits(afe, AFE_IRQ_MCU_EN, BIT(IRQ0_MCU_EN_SFT),
			BIT(IRQ0_MCU_EN_SFT));
	return 0;
}

static int mt6785_pcm_trigger(struct snd_pcm_substream *substream, int cmd)
{
	struct mt6785_afe_card *afe = snd_pcm_substream_chip(substream);
	unsigned long flags;
	int ret = 0;

	if (!afe->hw_enabled) {
		if (cmd == SNDRV_PCM_TRIGGER_START || cmd == SNDRV_PCM_TRIGGER_RESUME)
			afe->running = true;
		else if (cmd == SNDRV_PCM_TRIGGER_STOP || cmd == SNDRV_PCM_TRIGGER_SUSPEND)
			afe->running = false;
		return 0;
	}

	spin_lock_irqsave(&afe->lock, flags);
	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		afe_update_bits(afe, AFE_DAC_CON0, BIT(AFE_ON_SFT) | BIT(DL1_ON_SFT),
				BIT(AFE_ON_SFT) | BIT(DL1_ON_SFT));
		if (route_i2s3)
			afe_update_bits(afe, AFE_I2S_CON3, BIT(I2S_EN_SFT), BIT(I2S_EN_SFT));
		if (route_adda) {
			afe_update_bits(afe, AFE_ADDA_UL_DL_CON0,
					BIT(ADDA_AFE_ON_SFT) | BIT(AFE_ADDA_FIFO_AUTO_RST_SFT),
					BIT(ADDA_AFE_ON_SFT) | BIT(AFE_ADDA_FIFO_AUTO_RST_SFT));
			afe_update_bits(afe, AFE_ADDA_DL_SRC2_CON0,
					BIT(DL_2_SRC_ON_TMP_CTL_PRE_SFT),
					BIT(DL_2_SRC_ON_TMP_CTL_PRE_SFT));
		}
		afe_update_bits(afe, AFE_IRQ_MCU_CON0, BIT(IRQ0_MCU_ON_SFT),
				BIT(IRQ0_MCU_ON_SFT));
		afe->running = true;
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		afe->running = false;
		afe_update_bits(afe, AFE_IRQ_MCU_CON0, BIT(IRQ0_MCU_ON_SFT), 0);
		writel(BIT(IRQ0_MCU_CLR_SFT), afe->base + AFE_IRQ_MCU_CLR);
		afe_update_bits(afe, AFE_ADDA_DL_SRC2_CON0,
				BIT(DL_2_SRC_ON_TMP_CTL_PRE_SFT), 0);
		afe_update_bits(afe, AFE_I2S_CON3, BIT(I2S_EN_SFT), 0);
		afe_update_bits(afe, AFE_DAC_CON0, BIT(DL1_ON_SFT), 0);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	spin_unlock_irqrestore(&afe->lock, flags);
	return ret;
}

static snd_pcm_uframes_t mt6785_pcm_pointer(struct snd_pcm_substream *substream)
{
	struct mt6785_afe_card *afe = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *rt = substream->runtime;
	u32 cur, base;

	if (!afe->hw_enabled)
		return 0;

	cur = readl(afe->base + AFE_DL1_CUR);
	base = lower_32_bits(rt->dma_addr);
	if (cur < base)
		return 0;

	return bytes_to_frames(rt, cur - base);
}

static const struct snd_pcm_ops mt6785_pcm_ops = {
	.open = mt6785_pcm_open,
	.close = mt6785_pcm_close,
	.prepare = mt6785_pcm_prepare,
	.trigger = mt6785_pcm_trigger,
	.pointer = mt6785_pcm_pointer,
};

static int map_afe_irq(void)
{
	struct device_node *gic_np;
	struct irq_fwspec fwspec = { 0 };

	gic_np = of_find_compatible_node(NULL, NULL, "arm,gic-v3");
	if (!gic_np)
		return -ENODEV;

	fwspec.fwnode = of_fwnode_handle(gic_np);
	fwspec.param_count = 3;
	fwspec.param[0] = 0; /* GIC_SPI */
	fwspec.param[1] = MT6785_AFE_IRQ_SPI;
	fwspec.param[2] = IRQ_TYPE_LEVEL_LOW;

	of_node_put(gic_np);
	return irq_create_fwspec_mapping(&fwspec);
}

static int mt6785_afe_probe(struct platform_device *pdev)
{
	struct mt6785_afe_card *afe;
	struct snd_card *card;
	struct snd_pcm *pcm;
	int ret;

	ret = dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(34));
	if (ret)
		dev_warn(&pdev->dev, "34-bit DMA mask failed, falling back to 32-bit\n");

	ret = snd_card_new(&pdev->dev, -1, "mt6785-begonia", THIS_MODULE,
			   sizeof(*afe), &card);
	if (ret)
		return ret;

	afe = card->private_data;
	afe->dev = &pdev->dev;
	afe->card = card;
	spin_lock_init(&afe->lock);
	platform_set_drvdata(pdev, afe);

	strscpy(card->driver, "mt6785-afe", sizeof(card->driver));
	strscpy(card->shortname, "Begonia MT6785 Audio", sizeof(card->shortname));
	strscpy(card->longname, "Xiaomi Redmi Note 8 Pro MT6785 AFE", sizeof(card->longname));

	/* Resolve clocks from existing DT providers */
	afe->clk_infra_aud  = get_of_clk_id("mediatek,mt6785-infracfg", MT6785_CLK_INFRA_AUDIO);
	afe->clk_infra_26m  = get_of_clk_id("mediatek,mt6785-infracfg", MT6785_CLK_INFRA_AUDIO_26M);
	afe->clk_top_aud    = get_of_clk_id("mediatek,mt6785-topckgen", MT6785_CLK_TOP_AUDIO);
	afe->clk_top_intbus = get_of_clk_id("mediatek,mt6785-topckgen", MT6785_CLK_TOP_AUDIO_INTBUS);
	afe->clk_aud_afe    = get_of_clk_id("mediatek,mt6785-audsys", MT6785_CLK_AUD_AFE);
	afe->clk_aud_dac    = get_of_clk_id("mediatek,mt6785-audsys", MT6785_CLK_AUD_DAC);
	afe->clk_aud_i2s3   = get_of_clk_id("mediatek,mt6785-audsys", MT6785_CLK_AUD_I2S3);

	dev_info(&pdev->dev,
		 "clks: infra=%d infra26=%d top=%d intbus=%d afe=%d dac=%d i2s3=%d\n",
		 !IS_ERR(afe->clk_infra_aud), !IS_ERR(afe->clk_infra_26m),
		 !IS_ERR(afe->clk_top_aud), !IS_ERR(afe->clk_top_intbus),
		 !IS_ERR(afe->clk_aud_afe), !IS_ERR(afe->clk_aud_dac),
		 !IS_ERR(afe->clk_aud_i2s3));

	afe->irq = map_afe_irq();
	dev_info(&pdev->dev, "mapped AFE GIC_SPI %d -> Linux IRQ %d\n",
		 MT6785_AFE_IRQ_SPI, afe->irq);

	if (enable_hw) {
		pm_runtime_enable(&pdev->dev);
		ret = pm_runtime_get_sync(&pdev->dev);
		if (ret < 0) {
			dev_warn(&pdev->dev,
				 "pm_runtime_get_sync failed (%d), continuing\n", ret);
			pm_runtime_put_noidle(&pdev->dev);
		}

		if (IS_ERR(afe->clk_infra_aud) || IS_ERR(afe->clk_infra_26m) ||
		    IS_ERR(afe->clk_top_aud) || IS_ERR(afe->clk_top_intbus) ||
		    IS_ERR(afe->clk_aud_afe) || IS_ERR(afe->clk_aud_dac) ||
		    IS_ERR(afe->clk_aud_i2s3)) {
			dev_err(&pdev->dev, "cannot enable_hw: missing clock(s)\n");
			ret = -ENOENT;
			goto err_card;
		}
		if (afe->irq <= 0) {
			dev_err(&pdev->dev, "cannot enable_hw: invalid IRQ\n");
			ret = -ENXIO;
			goto err_card;
		}

		afe->base = ioremap(MT6785_AFE_BASE_PHYS, MT6785_AFE_SIZE);
		if (!afe->base) {
			ret = -ENOMEM;
			goto err_card;
		}

		ret = afe_enable_clocks(afe);
		if (ret) {
			dev_err(&pdev->dev, "afe_enable_clocks failed: %d\n", ret);
			goto err_unmap;
		}

		ret = request_irq(afe->irq, mt6785_afe_irq_handler,
				  IRQF_SHARED, "mt6785-afe", afe);
		if (ret) {
			dev_err(&pdev->dev, "request_irq(%d) failed: %d\n", afe->irq, ret);
			goto err_clks;
		}

		afe->hw_enabled = true;
		dev_info(&pdev->dev, "AFE MMIO active at 0x%x (enable_hw=1)\n",
			 MT6785_AFE_BASE_PHYS);
	} else {
		dev_info(&pdev->dev,
			 "safe probe mode (enable_hw=0): ALSA card registered, MMIO untouched\n");
	}

	ret = snd_pcm_new(card, "MT6785 DL1", 0, 1, 0, &pcm);
	if (ret)
		goto err_irq;

	pcm->private_data = afe;
	strscpy(pcm->name, "MT6785 DL1 Playback", sizeof(pcm->name));
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &mt6785_pcm_ops);
	snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_DEV, &pdev->dev,
				       64 * 1024, 256 * 1024);
	afe->pcm = pcm;

	ret = snd_card_register(card);
	if (ret)
		goto err_irq;

	return 0;

err_irq:
	if (afe->hw_enabled)
		free_irq(afe->irq, afe);
err_clks:
	if (afe->hw_enabled)
		afe_disable_clocks(afe);
err_unmap:
	if (afe->base)
		iounmap(afe->base);
err_card:
	snd_card_free(card);
	return ret;
}

static void mt6785_afe_remove(struct platform_device *pdev)
{
	struct mt6785_afe_card *afe = platform_get_drvdata(pdev);

	if (afe->hw_enabled) {
		free_irq(afe->irq, afe);
		afe_disable_clocks(afe);
		pm_runtime_put_sync(&pdev->dev);
		pm_runtime_disable(&pdev->dev);
	}
	if (afe->base)
		iounmap(afe->base);
	if (!IS_ERR_OR_NULL(afe->clk_aud_i2s3)) clk_put(afe->clk_aud_i2s3);
	if (!IS_ERR_OR_NULL(afe->clk_aud_dac)) clk_put(afe->clk_aud_dac);
	if (!IS_ERR_OR_NULL(afe->clk_aud_afe)) clk_put(afe->clk_aud_afe);
	if (!IS_ERR_OR_NULL(afe->clk_top_intbus)) clk_put(afe->clk_top_intbus);
	if (!IS_ERR_OR_NULL(afe->clk_top_aud)) clk_put(afe->clk_top_aud);
	if (!IS_ERR_OR_NULL(afe->clk_infra_26m)) clk_put(afe->clk_infra_26m);
	if (!IS_ERR_OR_NULL(afe->clk_infra_aud)) clk_put(afe->clk_infra_aud);

	snd_card_free(afe->card);
}

static const struct of_device_id mt6785_afe_of_match[] = {
	{ .compatible = "mediatek,mt6785-afe-begonia" },
	{ }
};
MODULE_DEVICE_TABLE(of, mt6785_afe_of_match);

static struct platform_driver mt6785_afe_driver = {
	.driver = {
		.name = "mt6785-afe-begonia",
		.of_match_table = mt6785_afe_of_match,
	},
	.probe = mt6785_afe_probe,
	.remove = mt6785_afe_remove,
};

static int __init mt6785_afe_begonia_init(void)
{
	struct device_node *np;
	int ret;

	ret = platform_driver_register(&mt6785_afe_driver);
	if (ret)
		return ret;

	/* Prefer DT-instantiated node (gives power-domains & pinctrl automatically) */
	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6785-afe-begonia");
	if (np) {
		of_node_put(np);
		return 0;
	}

	g_pdev = platform_device_register_simple("mt6785-afe-begonia", -1, NULL, 0);
	if (IS_ERR(g_pdev)) {
		ret = PTR_ERR(g_pdev);
		g_pdev = NULL;
		platform_driver_unregister(&mt6785_afe_driver);
		return ret;
	}

	return 0;
}

static void __exit mt6785_afe_begonia_exit(void)
{
	if (g_pdev)
		platform_device_unregister(g_pdev);
	platform_driver_unregister(&mt6785_afe_driver);
}

module_init(mt6785_afe_begonia_init);
module_exit(mt6785_afe_begonia_exit);

MODULE_AUTHOR("PedrinSEP / Antigravity");
MODULE_DESCRIPTION("Minimal native ALSA PCM/AFE driver for MediaTek MT6785 (xiaomi-begonia)");
MODULE_LICENSE("GPL");
