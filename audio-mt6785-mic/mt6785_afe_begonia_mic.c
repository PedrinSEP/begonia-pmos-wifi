// SPDX-License-Identifier: GPL-2.0-only
/*
 * Experimental standalone ALSA capture driver for MT6785 VUL12 (UL1 microphones)
 * on Xiaomi Redmi Note 8 Pro (xiaomi-begonia).
 *
 * Kept separate from mt6785_afe_begonia.c so verified speaker playback stays
 * completely untouched until real-silicon microphone testing is complete.
 *
 * Hardware map (verified against k419 sound/soc/mediatek/mt6785/mt6785-reg.h
 * and /vendor/etc/audio_device.xml):
 *   - VUL12 DMA: CON0=0x0374, BASE=0x037c/0x0378, CUR=0x0384/0x0380, END=0x038c/0x0388
 *   - Enable bit: AFE_DAC_CON0 (0x0010) BIT(31) (VUL12_ON_SFT)
 *   - Crossbar: AFE_CONN21 (0x0470) <- BIT(3) (I_ADDA_UL_CH1)
 *               AFE_CONN22 (0x0474) <- BIT(4) (I_ADDA_UL_CH2)
 *   - ADDA UL:  AFE_ADDA_UL_SRC_CON0 (0x0114), rate at BIT(17..19), enable BIT(0)
 *   - IRQ1:     CON1=0x02e4 (shift 4), CNT1=0x03ac, CON0=0x03a0 (BIT 1),
 *               STATUS=0x03a4 (BIT 1), CLR=0x03a8 (BIT 1), EN=0x03b4 (BIT 1)
 *   - Mic routing (PMIC MT6359 side):
 *       Mic1 (bottom): AIN0 -> PGA_L -> ADC_L -> UL1_CH1
 *       Mic2 (top):    AIN2 -> PGA_R -> ADC_R -> UL1_CH2
 *
 * Safe default: enable_hw=0 (registers card without touching AFE MMIO).
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/irqdomain.h>
#include <linux/interrupt.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/dma-mapping.h>
#include <linux/hrtimer.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>

#define MT6785_AFE_BASE_PHYS		0x11210000
#define MT6785_AFE_SIZE			0x1000
#define MT6785_AFE_IRQ_SPI		184

#define AFE_DAC_CON0			0x0010
#define   AFE_ON_SFT			0
#define   VUL12_ON_SFT			31
#define AFE_ADDA_UL_SRC_CON0		0x0114
#define   UL_SRC_ON_TMP_CTL_SFT		0
#define   UL_VOICE_MODE_CH1_CH2_SFT	17
#define AFE_ADDA_UL_DL_CON0		0x0124
#define   ADDA_AFE_ON_SFT		0
#define AFE_IRQ_MCU_CON1		0x02e4
#define   IRQ1_MCU_MODE_SFT		4
#define AFE_VUL12_CON0			0x0374
#define   VUL12_HD_MODE_SFT		0
#define   VUL12_NORMAL_MODE_SFT		5
#define   VUL12_MODE_SFT		24
#define AFE_VUL12_BASE_MSB		0x0378
#define AFE_VUL12_BASE			0x037c
#define AFE_VUL12_CUR_MSB		0x0380
#define AFE_VUL12_CUR			0x0384
#define AFE_VUL12_END_MSB		0x0388
#define AFE_VUL12_END			0x038c
#define AFE_IRQ_MCU_CON0		0x03a0
#define   IRQ1_MCU_ON_SFT		1
#define AFE_IRQ_MCU_STATUS		0x03a4
#define AFE_IRQ_MCU_CLR			0x03a8
#define   IRQ1_MCU_CLR_SFT		1
#define AFE_IRQ_MCU_CNT1		0x03ac
#define AFE_IRQ_MCU_EN			0x03b4
#define   IRQ1_MCU_EN_SFT		1
#define AFE_CONN21			0x0470
#define AFE_CONN22			0x0474
#define   I_ADDA_UL_CH1			3
#define   I_ADDA_UL_CH2			4
#define AFE_VUL12_RCH_MON		0x0b80
#define AFE_VUL12_LCH_MON		0x0b84
#define AFE_ADDA_MTKAIF_CFG0		0x0e00
#define AFE_AUD_PAD_TOP			0x0e40
#define AFE_ADDA_MTKAIF_MON0		0x0e34
#define AFE_ADDA_MTKAIF_MON1		0x0e38
#define AFE_CONN_24BIT			0x0048
#define AFE_CONN_24BIT_1		0x0994

static bool enable_hw;
module_param(enable_hw, bool, 0444);
MODULE_PARM_DESC(enable_hw, "Enable VUL12 AFE MMIO/DMA capture (default: 0 safe probe)");

static unsigned int mtkaif_cfg0 = 0x80010000; /* PROTOCOL_2_CLK_P2 + CLKINV_ADC */
module_param(mtkaif_cfg0, uint, 0644);
MODULE_PARM_DESC(mtkaif_cfg0, "AFE_ADDA_MTKAIF_CFG0 value (default: 0x80010000)");

static bool ul_hpf = true; /* Enable UL_IIR_ON_TMP_CTL (BIT 10) + 50Hz HPF (4 << 7) DC blocker */
module_param(ul_hpf, bool, 0644);
MODULE_PARM_DESC(ul_hpf, "Enable AFE_ADDA_UL_SRC_CON0 hardware 50Hz IIR DC-removal filter (default: 1)");

struct mt6785_mic_card {
	struct device *dev;
	struct snd_card *card;
	struct snd_pcm_substream *substream;
	void __iomem *base;
	struct clk *clk_aud_adc;
	struct clk *clk_aud_adc_hires;
	int irq;
	bool hw_enabled;
	bool running;
	struct hrtimer poll_timer;
	ktime_t poll_interval;
	spinlock_t lock;
};

static struct platform_device *g_pdev;

static unsigned int rate_to_afe_fs(unsigned int rate)
{
	switch (rate) {
	case 8000:  return 0;
	case 16000: return 4;
	case 32000: return 8;
	case 48000:
	default:    return 10;
	}
}

static unsigned int rate_to_ul_fs(unsigned int rate)
{
	switch (rate) {
	case 8000:  return 0;
	case 16000: return 1;
	case 32000: return 2;
	case 48000:
	default:    return 3;
	}
}

static inline void afe_update_bits(struct mt6785_mic_card *mic,
				   u32 reg, u32 mask, u32 val)
{
	u32 tmp = readl(mic->base + reg);

	writel((tmp & ~mask) | (val & mask), mic->base + reg);
}

static struct clk *get_of_clk_id(const char *compat, unsigned int id)
{
	struct device_node *np;
	struct of_phandle_args args = { 0 };
	struct clk *clk;

	np = of_find_compatible_node(NULL, NULL, compat);
	if (!np)
		return ERR_PTR(-ENODEV);
	args.np = np;
	args.args_count = 1;
	args.args[0] = id;
	clk = of_clk_get_from_provider(&args);
	of_node_put(np);
	return clk;
}

static int map_afe_irq(void)
{
	struct device_node *np;
	struct irq_fwspec fwspec = { 0 };

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt6785-sysirq");
	if (!np)
		return -ENODEV;
	fwspec.fwnode = of_fwnode_handle(np);
	fwspec.param_count = 3;
	fwspec.param[0] = 0;
	fwspec.param[1] = MT6785_AFE_IRQ_SPI;
	fwspec.param[2] = IRQ_TYPE_LEVEL_LOW;
	of_node_put(np);
	return irq_create_fwspec_mapping(&fwspec);
}

static const struct snd_pcm_hardware mt6785_mic_hw = {
	.info = SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_MMAP_VALID |
		SNDRV_PCM_INFO_INTERLEAVED |
		SNDRV_PCM_INFO_BLOCK_TRANSFER,
	.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S32_LE,
	.rates = SNDRV_PCM_RATE_16000 | SNDRV_PCM_RATE_48000,
	.rate_min = 16000,
	.rate_max = 48000,
	.channels_min = 2,
	.channels_max = 2,
	.buffer_bytes_max = 256 * 1024,
	.period_bytes_min = 1024,
	.period_bytes_max = 64 * 1024,
	.periods_min = 2,
	.periods_max = 64,
};

static irqreturn_t mt6785_mic_irq(int irq, void *dev_id)
{
	struct mt6785_mic_card *mic = dev_id;

	if (!mic->hw_enabled)
		return IRQ_NONE;
	if (!(readl(mic->base + AFE_IRQ_MCU_STATUS) & BIT(1)))
		return IRQ_NONE;
	writel(BIT(1), mic->base + AFE_IRQ_MCU_CLR);
	if (mic->running && mic->substream)
		snd_pcm_period_elapsed(mic->substream);
	return IRQ_HANDLED;
}

static enum hrtimer_restart mt6785_mic_poll(struct hrtimer *t)
{
	struct mt6785_mic_card *mic = container_of(t, struct mt6785_mic_card, poll_timer);

	if (!mic->running || !mic->hw_enabled)
		return HRTIMER_NORESTART;
	if (readl(mic->base + AFE_IRQ_MCU_STATUS) & BIT(1)) {
		writel(BIT(1), mic->base + AFE_IRQ_MCU_CLR);
		if (mic->substream)
			snd_pcm_period_elapsed(mic->substream);
	}
	hrtimer_forward_now(t, mic->poll_interval);
	return HRTIMER_RESTART;
}

static int mic_open(struct snd_pcm_substream *sub)
{
	struct mt6785_mic_card *mic = snd_pcm_substream_chip(sub);

	sub->runtime->hw = mt6785_mic_hw;
	mic->substream = sub;
	return 0;
}

static int mic_close(struct snd_pcm_substream *sub)
{
	struct mt6785_mic_card *mic = snd_pcm_substream_chip(sub);

	mic->running = false;
	hrtimer_cancel(&mic->poll_timer);
	mic->substream = NULL;
	return 0;
}

static int mic_prepare(struct snd_pcm_substream *sub)
{
	struct mt6785_mic_card *mic = snd_pcm_substream_chip(sub);
	struct snd_pcm_runtime *rt = sub->runtime;
	u32 fs = rate_to_afe_fs(rt->rate);
	u32 ul_fs = rate_to_ul_fs(rt->rate);
	u32 wlen = (snd_pcm_format_width(rt->format) > 16) ? 1 : 0;
	dma_addr_t base = rt->dma_addr;
	dma_addr_t end = base + snd_pcm_lib_buffer_bytes(sub) - 1;

	if (!mic->hw_enabled)
		return 0;

	writel(lower_32_bits(base), mic->base + AFE_VUL12_BASE);
	writel(upper_32_bits(base), mic->base + AFE_VUL12_BASE_MSB);
	writel(lower_32_bits(end), mic->base + AFE_VUL12_END);
	writel(upper_32_bits(end), mic->base + AFE_VUL12_END_MSB);
	writel((fs << VUL12_MODE_SFT) |
	       (1 << VUL12_NORMAL_MODE_SFT) |
	       (wlen ? (1 << VUL12_HD_MODE_SFT) : 0),
	       mic->base + AFE_VUL12_CON0);

	writel(0xffffffff, mic->base + AFE_CONN_24BIT);
	writel(0xffffffff, mic->base + AFE_CONN_24BIT_1);
	afe_update_bits(mic, AFE_CONN21, BIT(I_ADDA_UL_CH1), BIT(I_ADDA_UL_CH1));
	afe_update_bits(mic, AFE_CONN22, BIT(I_ADDA_UL_CH2), BIT(I_ADDA_UL_CH2));
	afe_update_bits(mic, AFE_ADDA_UL_SRC_CON0,
			BIT(31) | BIT(10) | (0x7 << 7) | (0x7 << UL_VOICE_MODE_CH1_CH2_SFT),
			(ul_hpf ? (BIT(10) | (4 << 7)) : 0) | (ul_fs << UL_VOICE_MODE_CH1_CH2_SFT));
	/* MTKAIF_PROTOCOL_2_CLK_P2 RX FIFO enable (exact Begonia mt6785-mt6359.c!) */
	writel(mtkaif_cfg0, mic->base + AFE_ADDA_MTKAIF_CFG0);
	writel(0x38, mic->base + AFE_AUD_PAD_TOP);
	writel(0x39, mic->base + AFE_AUD_PAD_TOP);

	writel(rt->period_size, mic->base + AFE_IRQ_MCU_CNT1);
	afe_update_bits(mic, AFE_IRQ_MCU_CON1, 0xf << IRQ1_MCU_MODE_SFT,
			fs << IRQ1_MCU_MODE_SFT);
	afe_update_bits(mic, AFE_IRQ_MCU_EN, BIT(IRQ1_MCU_EN_SFT),
			BIT(IRQ1_MCU_EN_SFT));
	mic->poll_interval = ns_to_ktime(max_t(u64, 5000000ULL,
					       div_u64((u64)rt->period_size * 500000000ULL,
						       rt->rate ? rt->rate : 48000)));
	return 0;
}

static int mic_trigger(struct snd_pcm_substream *sub, int cmd)
{
	struct mt6785_mic_card *mic = snd_pcm_substream_chip(sub);
	unsigned long flags;
	int ret = 0;

	if (!mic->hw_enabled) {
		mic->running = (cmd == SNDRV_PCM_TRIGGER_START ||
				cmd == SNDRV_PCM_TRIGGER_RESUME);
		return 0;
	}

	spin_lock_irqsave(&mic->lock, flags);
	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		/* Enable AFE & ADDA clocks FIRST so MTKAIF RX FIFO locks on the very first open! */
		afe_update_bits(mic, AFE_DAC_CON0,
				BIT(AFE_ON_SFT) | BIT(VUL12_ON_SFT),
				BIT(AFE_ON_SFT) | BIT(VUL12_ON_SFT));
		afe_update_bits(mic, AFE_ADDA_UL_DL_CON0,
				BIT(ADDA_AFE_ON_SFT), BIT(ADDA_AFE_ON_SFT));
		udelay(50);
		writel(0x38, mic->base + AFE_AUD_PAD_TOP);
		writel(0x39, mic->base + AFE_AUD_PAD_TOP);
		afe_update_bits(mic, AFE_ADDA_UL_SRC_CON0,
				BIT(UL_SRC_ON_TMP_CTL_SFT),
				BIT(UL_SRC_ON_TMP_CTL_SFT));
		afe_update_bits(mic, AFE_IRQ_MCU_CON0,
				BIT(IRQ1_MCU_ON_SFT), BIT(IRQ1_MCU_ON_SFT));
		mic->running = true;
		hrtimer_start(&mic->poll_timer, mic->poll_interval, HRTIMER_MODE_REL);
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		mic->running = false;
		dev_info(mic->dev,
			 "capture stop: cur=%#x base=%#x dac=%#x ulsrc=%#x pad=%#x mon=%#x/%#x lch=%#x rch=%#x c21=%#x c22=%#x\n",
			 readl(mic->base + AFE_VUL12_CUR),
			 readl(mic->base + AFE_VUL12_BASE),
			 readl(mic->base + AFE_DAC_CON0),
			 readl(mic->base + AFE_ADDA_UL_SRC_CON0),
			 readl(mic->base + AFE_AUD_PAD_TOP),
			 readl(mic->base + AFE_ADDA_MTKAIF_MON0),
			 readl(mic->base + AFE_ADDA_MTKAIF_MON1),
			 readl(mic->base + AFE_VUL12_LCH_MON),
			 readl(mic->base + AFE_VUL12_RCH_MON),
			 readl(mic->base + AFE_CONN21),
			 readl(mic->base + AFE_CONN22));
		afe_update_bits(mic, AFE_IRQ_MCU_CON0, BIT(IRQ1_MCU_ON_SFT), 0);
		writel(BIT(IRQ1_MCU_CLR_SFT), mic->base + AFE_IRQ_MCU_CLR);
		afe_update_bits(mic, AFE_ADDA_UL_SRC_CON0,
				BIT(UL_SRC_ON_TMP_CTL_SFT), 0);
		afe_update_bits(mic, AFE_DAC_CON0, BIT(VUL12_ON_SFT), 0);
		afe_update_bits(mic, AFE_AUD_PAD_TOP, BIT(0), 0);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	spin_unlock_irqrestore(&mic->lock, flags);
	if (cmd == SNDRV_PCM_TRIGGER_STOP || cmd == SNDRV_PCM_TRIGGER_SUSPEND)
		hrtimer_try_to_cancel(&mic->poll_timer);
	return ret;
}

static snd_pcm_uframes_t mic_pointer(struct snd_pcm_substream *sub)
{
	struct mt6785_mic_card *mic = snd_pcm_substream_chip(sub);
	struct snd_pcm_runtime *rt = sub->runtime;
	u32 cur, base;

	if (!mic->hw_enabled)
		return 0;
	cur = readl(mic->base + AFE_VUL12_CUR);
	base = lower_32_bits(rt->dma_addr);
	return (cur < base) ? 0 : bytes_to_frames(rt, cur - base);
}

static const struct snd_pcm_ops mic_ops = {
	.open = mic_open,
	.close = mic_close,
	.prepare = mic_prepare,
	.trigger = mic_trigger,
	.pointer = mic_pointer,
};

static int mic_probe(struct platform_device *pdev)
{
	struct mt6785_mic_card *mic;
	struct snd_card *card;
	struct snd_pcm *pcm;
	int ret;

	dma_set_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(34));
	ret = snd_card_new(&pdev->dev, -1, "mt6785-mic", THIS_MODULE,
			   sizeof(*mic), &card);
	if (ret)
		return ret;

	mic = card->private_data;
	mic->dev = &pdev->dev;
	mic->card = card;
	spin_lock_init(&mic->lock);
	hrtimer_setup(&mic->poll_timer, mt6785_mic_poll, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	platform_set_drvdata(pdev, mic);

	strscpy(card->driver, "mt6785-mic", sizeof(card->driver));
	strscpy(card->shortname, "Begonia MT6785 Mic", sizeof(card->shortname));
	strscpy(card->longname, "Xiaomi Redmi Note 8 Pro MT6785 VUL12 Capture",
		sizeof(card->longname));

	if (enable_hw) {
		mic->clk_aud_adc = get_of_clk_id("mediatek,mt6785-audsys", 6);
		if (!IS_ERR_OR_NULL(mic->clk_aud_adc))
			clk_prepare_enable(mic->clk_aud_adc);
		mic->base = ioremap(MT6785_AFE_BASE_PHYS, MT6785_AFE_SIZE);
		mic->irq = map_afe_irq();
		if (!mic->base || mic->irq <= 0) {
			ret = -ENXIO;
			goto err_free;
		}
		ret = request_irq(mic->irq, mt6785_mic_irq, IRQF_SHARED,
				  "mt6785-afe-mic", mic);
		if (ret)
			goto err_unmap;
		mic->hw_enabled = true;
	}

	ret = snd_pcm_new(card, "MT6785 VUL12", 0, 0, 1, &pcm);
	if (ret)
		goto err_irq;
	pcm->private_data = mic;
	strscpy(pcm->name, "MT6785 UL1 Capture", sizeof(pcm->name));
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_CAPTURE, &mic_ops);
	snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_DEV, &pdev->dev,
				       64 * 1024, 256 * 1024);

	ret = snd_card_register(card);
	if (ret)
		goto err_irq;
	return 0;

err_irq:
	if (mic->hw_enabled)
		free_irq(mic->irq, mic);
err_unmap:
	if (mic->base)
		iounmap(mic->base);
err_free:
	snd_card_free(card);
	return ret;
}

static void mic_remove(struct platform_device *pdev)
{
	struct mt6785_mic_card *mic = platform_get_drvdata(pdev);

	if (mic->hw_enabled) {
		hrtimer_cancel(&mic->poll_timer);
		free_irq(mic->irq, mic);
		if (mic->base)
			iounmap(mic->base);
		if (!IS_ERR_OR_NULL(mic->clk_aud_adc)) {
			clk_disable_unprepare(mic->clk_aud_adc);
			clk_put(mic->clk_aud_adc);
		}
	}
	snd_card_free(mic->card);
}

static struct platform_driver mic_drv = {
	.driver = { .name = "mt6785-afe-begonia-mic" },
	.probe = mic_probe,
	.remove = mic_remove,
};

static int __init mic_init(void)
{
	int ret = platform_driver_register(&mic_drv);

	if (ret)
		return ret;
	g_pdev = platform_device_register_simple("mt6785-afe-begonia-mic", -1, NULL, 0);
	if (IS_ERR(g_pdev)) {
		ret = PTR_ERR(g_pdev);
		g_pdev = NULL;
		platform_driver_unregister(&mic_drv);
	}
	return ret;
}

static void __exit mic_exit(void)
{
	if (g_pdev)
		platform_device_unregister(g_pdev);
	platform_driver_unregister(&mic_drv);
}

module_init(mic_init);
module_exit(mic_exit);

MODULE_AUTHOR("PedrinSEP / Antigravity");
MODULE_DESCRIPTION("Experimental MT6785 VUL12 (UL1) capture driver for xiaomi-begonia");
MODULE_LICENSE("GPL");
