// SPDX-License-Identifier: GPL-2.0-only
/*
 * Minimal native MT6359 PMIC analog output driver for Xiaomi Redmi Note 8 Pro
 * (xiaomi-begonia). Controls 3.5mm headphone jack (HPL/HPR) and earpiece (RCV)
 * using the exact mainline sound/soc/codecs/mt6359.c power/ramp sequences over
 * the parent MT6397/MT6359 PWRAP regmap.
 *
 * Modes (writable via /sys/module/mt6359_begonia/parameters/mode):
 *   off       - power down HPL/HPR/RCV and DL supplies (safe default)
 *   hp        - enable 3.5mm headphone jack (HPL/HPR) from MTKAIF DL1/ADDA
 *   rcv       - enable earpiece receiver (RCV) from MTKAIF DL1/ADDA
 *   hp_sgen   - enable HPL/HPR driven by MT6359 internal sine generator
 *   rcv_sgen  - enable RCV driven by MT6359 internal sine generator
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/string.h>

/* Exact MT6359 register map (sound/soc/codecs/mt6359.h) */
#define MT6359_SMT_CON1			0x0032
#define MT6359_DRV_CON2			0x003c
#define MT6359_DRV_CON3			0x003e
#define MT6359_DRV_CON4			0x0040
#define MT6359_GPIO_MODE2_SET		0x00da
#define MT6359_GPIO_MODE2_CLR		0x00dc
#define MT6359_GPIO_MODE3_SET		0x00e0
#define MT6359_GPIO_MODE3_CLR		0x00e2
#define MT6359_GPIO_MODE4_SET		0x00e6
#define MT6359_GPIO_MODE4_CLR		0x00e8
#define MT6359_GPIO_DIR0		0x00c0
#define MT6359_GPIO_DIR1		0x008e
#define MT6359_DCXO_CW12		0x07a8
#define MT6359_AUD_TOP_CKPDN_CON0	0x230c
#define MT6359_AUD_TOP_RST_CON0		0x2320
#define MT6359_AFE_UL_DL_CON0		0x2388
#define MT6359_AFE_DL_SRC2_CON0_L	0x238a
#define MT6359_AFE_UL_SRC_CON0_H	0x238c
#define MT6359_AFE_UL_SRC_CON0_L	0x238e
#define MT6359_AUDIO_TOP_CON0		0x2396
#define MT6359_AFUNC_AUD_CON0		0x239a
#define MT6359_AFUNC_AUD_CON2		0x239e
#define MT6359_AFE_ADDA_MTKAIF_CFG0	0x23ca
#define MT6359_AUDIO_DIG_CFG		0x23e4
#define MT6359_AUDIO_DIG_CFG1		0x23e6
#define MT6359_AFE_SGEN_CFG0		0x23d8
#define MT6359_AFE_SGEN_CFG1		0x23da
#define MT6359_AFE_AUD_PAD_TOP		0x23e8
#define MT6359_AFE_MTKAIF_MUX_CFG	0x23fa
#define MT6359_AFE_NCP_CFG0		0x24de
#define MT6359_AFE_NCP_CFG2		0x24e2
#define MT6359_AUDENC_ANA_CON0		0x2508
#define MT6359_AUDENC_ANA_CON1		0x250a
#define MT6359_AUDENC_ANA_CON5		0x2512
#define MT6359_AUDENC_ANA_CON14		0x2524
#define MT6359_AUDENC_ANA_CON15		0x2526
#define MT6359_AUDENC_ANA_CON16		0x2528
#define MT6359_AUDENC_ANA_CON17		0x252a
#define MT6359_AUDENC_ANA_CON18		0x252c
#define MT6359_AUDENC_ANA_CON19		0x252e
#define MT6359_AUDENC_ANA_CON20		0x2530
#define MT6359_AUDENC_ANA_CON21		0x2532
#define MT6359_AUDENC_ANA_CON23		0x2536
#define MT6359_AUDDEC_ANA_CON0		0x2588
#define MT6359_AUDDEC_ANA_CON1		0x258a
#define MT6359_AUDDEC_ANA_CON2		0x258c
#define MT6359_AUDDEC_ANA_CON4		0x2590
#define MT6359_AUDDEC_ANA_CON6		0x2594
#define MT6359_AUDDEC_ANA_CON9		0x259a
#define MT6359_AUDDEC_ANA_CON10		0x259c
#define MT6359_AUDDEC_ANA_CON11		0x259e
#define MT6359_AUDDEC_ANA_CON12		0x25a0
#define MT6359_AUDDEC_ANA_CON13		0x25a2
#define MT6359_AUDDEC_ANA_CON14		0x25a4
#define MT6359_ZCD_CON0			0x2608
#define MT6359_ZCD_CON2			0x260c
#define MT6359_ZCD_CON3			0x260e

/* ACCDET EINT0 jack-detection registers (sound/soc/codecs/mt6359.h) */
#define MT6359_ACCDET_CON1		0x268a
#define MT6359_ACCDET_CON2		0x268c
#define MT6359_ACCDET_CON3		0x268e
#define MT6359_ACCDET_CON4		0x2690
#define MT6359_ACCDET_CON5		0x2692
#define MT6359_ACCDET_CON6		0x2694
#define MT6359_ACCDET_CON14		0x26a4
#define MT6359_ACCDET_CON15		0x26a6
#define MT6359_ACCDET_CON18		0x26ac
#define MT6359_ACCDET_CON19		0x26ae
#define MT6359_ACCDET_CON20		0x26b0
#define MT6359_ACCDET_CON25		0x26ba
#define MT6359_ACCDET_CON26		0x26bc
#define MT6359_ACCDET_CON27		0x26be

#define RG_ACCDET_CK_PDN_SFT		0
#define RG_ACCDET_RST_SFT		1
#define RG_NCP_PDDIS_EN_SFT		0
#define RG_EINT0CONFIGACCDET_SFT	11
#define RG_EINT0HIRENB_SFT		12
#define RG_EINT0EN_SFT			2
#define ACCDET_SEQ_INIT_SFT		1
#define ACCDET_EINT0_INVERTER_SW_EN_SFT	6
#define ACCDET_EINT_M_PLUG_IN_NUM_SFT	12
#define ACCDET_EINT0_STABLE_VAL		0x0027 /* DA|EINT0_EN|CMPEN|CEN */
#define RG_ACCDET_MODE_ANA11_MODE2	0x008f
#define ACCDET_EINT0_MEM_IN_SFT		6
#define ACCDET_EINT0_MEM_IN_MASK	0x3
#define ACCDET_EINT0_CUR_IN_SFT		2
#define ACCDET_EINT0_CUR_IN_MASK	0x3
#define ACCDET_EINT0_IRQ_SFT		2
#define ACCDET_EINT0_IRQ_CLR_SFT	10
#define M_PLUG_IN			0
#define M_HP_PLUG_IN			2
#define M_PLUG_OUT			3

/* Gain indices (sound/soc/codecs/mt6359.h) */
#define DL_GAIN_8DB			0
#define DL_GAIN_0DB			8
#define DL_GAIN_N_22DB			30
#define DL_GAIN_N_40DB			0x1f
#define DL_GAIN_REG(g)			(((g) << 7) | (g))

/* Bit shifts */
#define RG_XO_AUDIO_EN_M_SFT		13
#define RG_CLKSQ_EN_SFT			0
#define RG_AUDGLB_PWRDN_VA32_SFT	4
#define RG_RSTB_DECODER_VA32_SFT	0
#define RG_AUDNCP_CK_PDN_SFT		6
#define RG_ZCD13M_CK_PDN_SFT		5
#define RG_AUDIF_CK_PDN_SFT		2
#define RG_AUD_CK_PDN_SFT		1
#define PDN_AFE_CTL_SFT			7
#define PDN_DAC_CTL_SFT			6
#define PWR_CLK_DIS_CTL_SFT		2
#define PDN_AFE_TESTMODEL_CTL_SFT	1
#define PDN_RESERVED_SFT		0
#define CCI_AFIFO_CLK_PWDB_SFT		1
#define RG_NCP_ON_SFT			0
#define AFE_ON_SFT			0
#define DL_2_SRC_ON_TMP_CTL_PRE_SFT	0
#define RG_AUDREFN_DERES_EN_SFT		8
#define RG_LCLDO_DEC_EN_VA32_SFT	0
#define RG_LCLDO_DEC_REMOTE_SFT		2
#define RG_NVREG_EN_VAUDP32_SFT		4
#define RG_AUDIBIASPWRDN_VAUDP32_SFT	8
#define RG_HPLOUTSTGCTRL_SFT		8
#define RG_HPROUTSTGCTRL_SFT		12
#define RG_HPPSHORT2VCM_SFT		11
#define SGEN_DAC_EN_CTL_SFT		7
#define SGEN_MUTE_SW_CTL_SFT		6
#define DRBIAS_HP_SFT			7
#define DRBIAS_HS_SFT			10
#define IBIAS_HP_SFT			0
#define IBIAS_HS_SFT			2
#define IBIAS_ZCD_SFT			6

enum mt6359_mode {
	MODE_OFF = 0,
	MODE_HP,
	MODE_RCV,
	MODE_HP_SGEN,
	MODE_RCV_SGEN,
};

struct mt6359_begonia {
	struct device *pmic_dev;
	struct regmap *regmap;
	struct regulator *vaud18;
	bool vaud18_on;
	bool accdet_on;
	bool mic_on;
	enum mt6359_mode mode;
	int hp_gain;
	int rcv_gain;
	struct mutex lock;
};

static struct mt6359_begonia g_ctx;

static const char *mode_name(enum mt6359_mode m)
{
	switch (m) {
	case MODE_HP:       return "hp";
	case MODE_RCV:      return "rcv";
	case MODE_HP_SGEN:  return "hp_sgen";
	case MODE_RCV_SGEN: return "rcv_sgen";
	default:            return "off";
	}
}

static bool valid_gain(int g)
{
	return (g >= DL_GAIN_8DB && g <= DL_GAIN_N_22DB) || g == DL_GAIN_N_40DB;
}

static void hp_main_output_ramp(struct regmap *rm, bool up)
{
	int i, stage;

	for (i = 0; i <= 7; i++) {
		stage = up ? i : (7 - i);
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON1,
				   0x7 << RG_HPLOUTSTGCTRL_SFT,
				   stage << RG_HPLOUTSTGCTRL_SFT);
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON1,
				   0x7 << RG_HPROUTSTGCTRL_SFT,
				   stage << RG_HPROUTSTGCTRL_SFT);
		usleep_range(600, 650);
	}
}

static void hp_aux_fb_ramp(struct regmap *rm, bool up)
{
	int i, stage;

	for (i = 0; i <= 0xf; i++) {
		stage = up ? i : (0xf - i);
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON9,
				   0xf << 12, stage << 12);
		usleep_range(600, 650);
	}
}

static void hp_pull_down(struct regmap *rm, bool en)
{
	int i;

	if (en) {
		for (i = 0; i <= 7; i++) {
			regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON2,
					   0x7 << RG_HPPSHORT2VCM_SFT,
					   i << RG_HPPSHORT2VCM_SFT);
			usleep_range(100, 150);
		}
	} else {
		for (i = 7; i >= 0; i--) {
			regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON2,
					   0x7 << RG_HPPSHORT2VCM_SFT,
					   i << RG_HPPSHORT2VCM_SFT);
			usleep_range(100, 150);
		}
	}
}

static void hp_vol_ramp(struct regmap *rm, int from, int to)
{
	int step, reg_idx, count;

	if (!valid_gain(from) || !valid_gain(to))
		return;
	if (to > from) {
		step = 1;
		count = to - from;
	} else {
		step = -1;
		count = from - to;
	}
	reg_idx = from;
	while (count-- > 0) {
		reg_idx += step;
		if (valid_gain(reg_idx)) {
			regmap_update_bits(rm, MT6359_ZCD_CON2,
					   0x0fff, DL_GAIN_REG(reg_idx));
			usleep_range(600, 650);
		}
	}
}

static void set_playback_gpio(struct regmap *rm, bool en)
{
	if (en) {
		regmap_update_bits(rm, MT6359_SMT_CON1, 0x3ff0, 0x3ff0);
		regmap_update_bits(rm, MT6359_DRV_CON2, 0xffff, 0x8888);
		regmap_update_bits(rm, MT6359_DRV_CON3, 0xffff, 0x8888);
		regmap_update_bits(rm, MT6359_DRV_CON4, 0x00ff, 0x0088);
		regmap_write(rm, MT6359_GPIO_MODE2_CLR, 0x0ffe);
		regmap_write(rm, MT6359_GPIO_MODE2_SET, 0x0249);
		regmap_write(rm, MT6359_GPIO_MODE3_CLR, 0x0006);
		regmap_write(rm, MT6359_GPIO_MODE3_SET, 0x0001);
	} else {
		regmap_write(rm, MT6359_GPIO_MODE2_CLR, 0x0ff8);
		regmap_update_bits(rm, MT6359_GPIO_DIR0, 0x7 << 9, 0x0);
	}
}

static void dump_regs(const char *tag)
{
	struct regmap *rm = g_ctx.regmap;
	static const struct {
		u32 reg;
		const char *name;
	} regs[] = {
		{ MT6359_DCXO_CW12,          "DCXO_CW12" },
		{ MT6359_AUD_TOP_CKPDN_CON0, "AUD_CKPDN0" },
		{ MT6359_AUDIO_TOP_CON0,     "AUDIO_TOP0" },
		{ MT6359_AFE_UL_DL_CON0,     "AFE_UL_DL0" },
		{ MT6359_AFE_DL_SRC2_CON0_L, "DL_SRC2_L" },
		{ MT6359_AFE_ADDA_MTKAIF_CFG0, "MTKAIF_CFG0" },
		{ MT6359_AFE_AUD_PAD_TOP,    "AUD_PAD_TOP" },
		{ MT6359_AFE_NCP_CFG0,       "NCP_CFG0" },
		{ MT6359_AFUNC_AUD_CON0,     "AFUNC0" },
		{ MT6359_AFUNC_AUD_CON2,     "AFUNC2" },
		{ MT6359_AUDDEC_ANA_CON0,    "DEC_CON0" },
		{ MT6359_AUDDEC_ANA_CON1,    "DEC_CON1" },
		{ MT6359_AUDDEC_ANA_CON6,    "DEC_CON6" },
		{ MT6359_AUDDEC_ANA_CON9,    "DEC_CON9" },
		{ MT6359_AUDDEC_ANA_CON13,   "DEC_CON13" },
		{ MT6359_AUDDEC_ANA_CON14,   "DEC_CON14" },
		{ MT6359_ZCD_CON2,           "ZCD_CON2" },
		{ MT6359_ZCD_CON3,           "ZCD_CON3" },
	};
	unsigned int val;
	int i;

	pr_info("mt6359_begonia: [%s] mode=%s\n", tag, mode_name(g_ctx.mode));
	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		if (!regmap_read(rm, regs[i].reg, &val))
			pr_info("mt6359_begonia:   %-12s (0x%04x) = 0x%04x\n",
				regs[i].name, regs[i].reg, val);
	}
}

static void dl_supply_power(bool on, bool sgen)
{
	struct regmap *rm = g_ctx.regmap;

	if (on) {
		if (g_ctx.vaud18 && !g_ctx.vaud18_on) {
			if (!regulator_enable(g_ctx.vaud18))
				g_ctx.vaud18_on = true;
		}
		set_playback_gpio(rm, true);
		regmap_write(rm, MT6359_ZCD_CON0, 0x0000);
		/* 1. CLK_BUF & AUDGLB & CLKSQ */
		regmap_update_bits(rm, MT6359_DCXO_CW12,
				   BIT(RG_XO_AUDIO_EN_M_SFT),
				   BIT(RG_XO_AUDIO_EN_M_SFT));
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON13,
				   BIT(RG_AUDGLB_PWRDN_VA32_SFT), 0);
		regmap_update_bits(rm, MT6359_AUDENC_ANA_CON23,
				   BIT(RG_CLKSQ_EN_SFT),
				   BIT(RG_CLKSQ_EN_SFT));
		/* 2. TOP_CK */
		regmap_update_bits(rm, MT6359_AUD_TOP_CKPDN_CON0,
				   BIT(RG_AUDNCP_CK_PDN_SFT) |
				   BIT(RG_ZCD13M_CK_PDN_SFT) |
				   BIT(RG_AUDIF_CK_PDN_SFT) |
				   BIT(RG_AUD_CK_PDN_SFT), 0);
		usleep_range(250, 300);
		/* 3. AUDIO_TOP_CON0 */
		regmap_update_bits(rm, MT6359_AUDIO_TOP_CON0,
				   BIT(PDN_AFE_CTL_SFT) |
				   BIT(PDN_DAC_CTL_SFT) |
				   BIT(PWR_CLK_DIS_CTL_SFT) |
				   BIT(PDN_RESERVED_SFT) |
				   (sgen ? BIT(PDN_AFE_TESTMODEL_CTL_SFT) : 0),
				   0);
		usleep_range(250, 300);
		/* 4. SDM & FIFO CLK */
		regmap_update_bits(rm, MT6359_AFUNC_AUD_CON2, 0xfffd, 0x0006);
		regmap_write(rm, MT6359_AFUNC_AUD_CON0, 0xcba1);
		regmap_update_bits(rm, MT6359_AFUNC_AUD_CON2, 0xfffd, 0x0003);
		regmap_update_bits(rm, MT6359_AFUNC_AUD_CON2, 0xfffd, 0x000b);
		regmap_update_bits(rm, MT6359_AFUNC_AUD_CON2,
				   BIT(CCI_AFIFO_CLK_PWDB_SFT),
				   BIT(CCI_AFIFO_CLK_PWDB_SFT));
		/* 5. NCP */
		regmap_write(rm, MT6359_AFE_NCP_CFG0, 0xc800);
		regmap_update_bits(rm, MT6359_AFE_NCP_CFG0,
				   BIT(RG_NCP_ON_SFT), BIT(RG_NCP_ON_SFT));
		/* 6. AFE_ON & DL_SRC2 */
		regmap_update_bits(rm, MT6359_AFE_UL_DL_CON0,
				   BIT(AFE_ON_SFT), BIT(AFE_ON_SFT));
		regmap_update_bits(rm, MT6359_AFE_DL_SRC2_CON0_L,
				   BIT(DL_2_SRC_ON_TMP_CTL_PRE_SFT),
				   BIT(DL_2_SRC_ON_TMP_CTL_PRE_SFT));
		if (sgen) {
			regmap_update_bits(rm, MT6359_AFE_SGEN_CFG0, 0xff3f, 0x0000);
			regmap_update_bits(rm, MT6359_AFE_SGEN_CFG1, 0xffff, 0x0001);
			regmap_update_bits(rm, MT6359_AFE_SGEN_CFG0,
					   BIT(SGEN_MUTE_SW_CTL_SFT), 0);
			regmap_update_bits(rm, MT6359_AFE_SGEN_CFG0,
					   BIT(SGEN_DAC_EN_CTL_SFT),
					   BIT(SGEN_DAC_EN_CTL_SFT));
		} else {
			regmap_update_bits(rm, MT6359_AFE_SGEN_CFG0,
					   BIT(SGEN_DAC_EN_CTL_SFT) |
					   BIT(SGEN_MUTE_SW_CTL_SFT),
					   BIT(SGEN_MUTE_SW_CTL_SFT));
		}
		/* 7. ESD_RESIST -> LDO -> LDO_REMOTE -> NV -> IBIST */
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON2,
				   BIT(RG_AUDREFN_DERES_EN_SFT),
				   BIT(RG_AUDREFN_DERES_EN_SFT));
		usleep_range(250, 270);
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON14,
				   BIT(RG_LCLDO_DEC_EN_VA32_SFT) |
				   BIT(RG_LCLDO_DEC_REMOTE_SFT) |
				   BIT(RG_NVREG_EN_VAUDP32_SFT),
				   BIT(RG_LCLDO_DEC_EN_VA32_SFT) |
				   BIT(RG_LCLDO_DEC_REMOTE_SFT) |
				   BIT(RG_NVREG_EN_VAUDP32_SFT));
		usleep_range(100, 120);
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON12,
				   BIT(RG_AUDIBIASPWRDN_VAUDP32_SFT), 0);
	} else {
		regmap_update_bits(rm, MT6359_AFE_SGEN_CFG0,
				   BIT(SGEN_DAC_EN_CTL_SFT) |
				   BIT(SGEN_MUTE_SW_CTL_SFT),
				   BIT(SGEN_MUTE_SW_CTL_SFT));
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON12,
				   BIT(RG_AUDIBIASPWRDN_VAUDP32_SFT),
				   BIT(RG_AUDIBIASPWRDN_VAUDP32_SFT));
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON14,
				   BIT(RG_LCLDO_DEC_EN_VA32_SFT) |
				   BIT(RG_LCLDO_DEC_REMOTE_SFT) |
				   BIT(RG_NVREG_EN_VAUDP32_SFT), 0);
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON2,
				   BIT(RG_AUDREFN_DERES_EN_SFT), 0);
		regmap_update_bits(rm, MT6359_AFE_DL_SRC2_CON0_L,
				   BIT(DL_2_SRC_ON_TMP_CTL_PRE_SFT), 0);
		regmap_update_bits(rm, MT6359_AFE_UL_DL_CON0,
				   BIT(AFE_ON_SFT), 0);
		regmap_update_bits(rm, MT6359_AFE_NCP_CFG0,
				   BIT(RG_NCP_ON_SFT), 0);
		regmap_update_bits(rm, MT6359_AFUNC_AUD_CON2, 0xfffd, 0x0000);
		regmap_write(rm, MT6359_AFUNC_AUD_CON0, 0xcba0);
		regmap_update_bits(rm, MT6359_AUDIO_TOP_CON0,
				   BIT(PDN_AFE_CTL_SFT) |
				   BIT(PDN_DAC_CTL_SFT) |
				   BIT(PWR_CLK_DIS_CTL_SFT) |
				   BIT(PDN_AFE_TESTMODEL_CTL_SFT) |
				   BIT(PDN_RESERVED_SFT),
				   BIT(PDN_AFE_CTL_SFT) |
				   BIT(PDN_DAC_CTL_SFT) |
				   BIT(PWR_CLK_DIS_CTL_SFT) |
				   BIT(PDN_AFE_TESTMODEL_CTL_SFT) |
				   BIT(PDN_RESERVED_SFT));
		regmap_update_bits(rm, MT6359_AUD_TOP_CKPDN_CON0,
				   BIT(RG_AUDNCP_CK_PDN_SFT) |
				   BIT(RG_ZCD13M_CK_PDN_SFT) |
				   BIT(RG_AUDIF_CK_PDN_SFT) |
				   BIT(RG_AUD_CK_PDN_SFT),
				   BIT(RG_AUDNCP_CK_PDN_SFT) |
				   BIT(RG_ZCD13M_CK_PDN_SFT) |
				   BIT(RG_AUDIF_CK_PDN_SFT) |
				   BIT(RG_AUD_CK_PDN_SFT));
		regmap_update_bits(rm, MT6359_AUDENC_ANA_CON23,
				   BIT(RG_CLKSQ_EN_SFT), 0);
		regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON13,
				   BIT(RG_AUDGLB_PWRDN_VA32_SFT),
				   BIT(RG_AUDGLB_PWRDN_VA32_SFT));
		regmap_update_bits(rm, MT6359_DCXO_CW12,
				   BIT(RG_XO_AUDIO_EN_M_SFT), 0);
		set_playback_gpio(rm, false);
		if (g_ctx.vaud18 && g_ctx.vaud18_on) {
			regulator_disable(g_ctx.vaud18);
			g_ctx.vaud18_on = false;
		}
	}
}

static void hp_analog_on(int gain_idx)
{
	struct regmap *rm = g_ctx.regmap;

	hp_pull_down(rm, true);
	regmap_write(rm, MT6359_ZCD_CON2, DL_GAIN_REG(DL_GAIN_N_22DB));
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON11, 0x7 << DRBIAS_HP_SFT,
			   1 << DRBIAS_HP_SFT); /* 5uA */
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON12, 0x3 << IBIAS_ZCD_SFT, 0);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON12, 0x3 << IBIAS_HP_SFT, 0);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON10, 0x0087);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON4, 0x0000);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON2, 0xf133);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x000c);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x003c);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0x0c00);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON0, 0x30c0);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON0, 0x30f0);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x00fc);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0x0e00);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0x0200);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x00ff);
	hp_main_output_ramp(rm, true);
	hp_aux_fb_ramp(rm, true);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x77cf);
	hp_vol_ramp(rm, DL_GAIN_N_22DB, gain_idx);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x77c3);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x7703);
	usleep_range(100, 120);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON13,
			   BIT(RG_RSTB_DECODER_VA32_SFT),
			   BIT(RG_RSTB_DECODER_VA32_SFT));
	regmap_write(rm, MT6359_AUDDEC_ANA_CON0, 0x30ff);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0xf200);
	usleep_range(100, 120);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON0, 0x32ff);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON0, 0x3aff);
	hp_pull_down(rm, false);
}

static void hp_analog_off(int gain_idx)
{
	struct regmap *rm = g_ctx.regmap;

	hp_pull_down(rm, true);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON0, 0x0f00, 0x0000);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON9, 0x0001, 0x0000);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON0, 0x000f, 0x0000);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON13,
			   BIT(RG_RSTB_DECODER_VA32_SFT), 0);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x77c3);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x77cf);
	hp_vol_ramp(rm, gain_idx, DL_GAIN_N_22DB);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON1, 0x77ff);
	hp_aux_fb_ramp(rm, false);
	hp_main_output_ramp(rm, false);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON1, 0x0003, 0x0000);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0x0e01);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0x0c01);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON1, 0x00c0, 0x0000);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON0, 0x0030, 0x0000);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON0, 0x00c0, 0x0000);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0x0201);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON1, 0x0030, 0x0000);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON1, 0x000c, 0x0000);
	regmap_write(rm, MT6359_ZCD_CON2, DL_GAIN_REG(DL_GAIN_N_40DB));
	regmap_write(rm, MT6359_AUDDEC_ANA_CON10, 0x0000);
}

static void rcv_analog_on(int gain_idx)
{
	struct regmap *rm = g_ctx.regmap;

	regmap_write(rm, MT6359_AUDDEC_ANA_CON6, 0x0010);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON11, 0x7 << DRBIAS_HS_SFT,
			   2 << DRBIAS_HS_SFT); /* 6uA */
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON12, 0x3 << IBIAS_ZCD_SFT,
			   1 << IBIAS_ZCD_SFT); /* 4uA */
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON12, 0x3 << IBIAS_HS_SFT,
			   1 << IBIAS_HS_SFT); /* 5uA */
	regmap_write(rm, MT6359_AUDDEC_ANA_CON6, 0x0090);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON10, 0x7000);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON6, 0x0092);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON6, 0x0093);
	regmap_write(rm, MT6359_ZCD_CON3, gain_idx);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON13,
			   BIT(RG_RSTB_DECODER_VA32_SFT),
			   BIT(RG_RSTB_DECODER_VA32_SFT));
	regmap_write(rm, MT6359_AUDDEC_ANA_CON0, 0x0009);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON9, 0x0001);
	regmap_write(rm, MT6359_AUDDEC_ANA_CON6, 0x009b);
}

static void rcv_analog_off(void)
{
	struct regmap *rm = g_ctx.regmap;

	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON6, 0x3 << 2, 0);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON0, 0x000f, 0);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON13,
			   BIT(RG_RSTB_DECODER_VA32_SFT), 0);
	regmap_write(rm, MT6359_ZCD_CON3, DL_GAIN_N_40DB);
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON6, 0x0003, 0);
}

static void apply_mode(enum mt6359_mode new_mode)
{
	mutex_lock(&g_ctx.lock);
	if (g_ctx.mode == new_mode) {
		mutex_unlock(&g_ctx.lock);
		return;
	}

	/* Tear down current mode first */
	if (g_ctx.mode == MODE_HP || g_ctx.mode == MODE_HP_SGEN) {
		hp_analog_off(g_ctx.hp_gain);
		dl_supply_power(false, false);
	} else if (g_ctx.mode == MODE_RCV || g_ctx.mode == MODE_RCV_SGEN) {
		rcv_analog_off();
		dl_supply_power(false, false);
	}

	g_ctx.mode = new_mode;
	switch (new_mode) {
	case MODE_HP:
		dl_supply_power(true, false);
		hp_analog_on(g_ctx.hp_gain);
		break;
	case MODE_HP_SGEN:
		dl_supply_power(true, true);
		hp_analog_on(g_ctx.hp_gain);
		break;
	case MODE_RCV:
		dl_supply_power(true, false);
		rcv_analog_on(g_ctx.rcv_gain);
		break;
	case MODE_RCV_SGEN:
		dl_supply_power(true, true);
		rcv_analog_on(g_ctx.rcv_gain);
		break;
	case MODE_OFF:
	default:
		break;
	}

	dump_regs("after-apply");
	mutex_unlock(&g_ctx.lock);
}

static int param_set_mode(const char *val, const struct kernel_param *kp)
{
	if (sysfs_streq(val, "off"))
		apply_mode(MODE_OFF);
	else if (sysfs_streq(val, "hp"))
		apply_mode(MODE_HP);
	else if (sysfs_streq(val, "rcv"))
		apply_mode(MODE_RCV);
	else if (sysfs_streq(val, "hp_sgen"))
		apply_mode(MODE_HP_SGEN);
	else if (sysfs_streq(val, "rcv_sgen"))
		apply_mode(MODE_RCV_SGEN);
	else
		return -EINVAL;
	return 0;
}

static int param_get_mode(char *buf, const struct kernel_param *kp)
{
	return sysfs_emit(buf, "%s\n", mode_name(g_ctx.mode));
}

static const struct kernel_param_ops mode_ops = {
	.set = param_set_mode,
	.get = param_get_mode,
};

module_param_cb(mode, &mode_ops, NULL, 0644);
MODULE_PARM_DESC(mode, "Output mode: off, hp, rcv, hp_sgen, rcv_sgen");

static char initial_mode[16] = "off";
module_param_string(init_mode, initial_mode, sizeof(initial_mode), 0444);
MODULE_PARM_DESC(init_mode, "Initial mode on probe (default: off)");

static int param_set_hp_gain(const char *val, const struct kernel_param *kp)
{
	int g, ret = kstrtoint(val, 0, &g);

	if (ret || !valid_gain(g))
		return ret ? ret : -EINVAL;
	mutex_lock(&g_ctx.lock);
	g_ctx.hp_gain = g;
	if (g_ctx.regmap && (g_ctx.mode == MODE_HP || g_ctx.mode == MODE_HP_SGEN))
		regmap_update_bits(g_ctx.regmap, MT6359_ZCD_CON2,
				   0x0fff, DL_GAIN_REG(g));
	mutex_unlock(&g_ctx.lock);
	return 0;
}

static int param_get_hp_gain(char *buf, const struct kernel_param *kp)
{
	return sysfs_emit(buf, "%d\n", g_ctx.hp_gain);
}

static const struct kernel_param_ops hp_gain_ops = {
	.set = param_set_hp_gain,
	.get = param_get_hp_gain,
};

static int hp_gain_param = 6; /* +2 dB: loud, clean S16_LE 0-100% slider */
module_param_cb(hp_gain, &hp_gain_ops, &hp_gain_param, 0644);
MODULE_PARM_DESC(hp_gain, "MT6359 HP gain index (0=+8dB, 8=0dB, 20=-12dB, 30=-22dB)");

static int rcv_gain_param = DL_GAIN_0DB;
module_param_named(rcv_gain, rcv_gain_param, int, 0644);
MODULE_PARM_DESC(rcv_gain, "MT6359 RCV gain index (0=+8dB, 8=0dB, 30=-22dB)");

static void accdet_eint0_init(bool on)
{
	struct regmap *rm = g_ctx.regmap;

	if (!rm)
		return;

	if (!on) {
		regmap_update_bits(rm, MT6359_ACCDET_CON1,
				   BIT(ACCDET_EINT0_INVERTER_SW_EN_SFT), 0);
		regmap_update_bits(rm, MT6359_ACCDET_CON20, 0x0100, 0);
		regmap_update_bits(rm, MT6359_AUDENC_ANA_CON20,
				   BIT(RG_EINT0EN_SFT), 0);
		regmap_update_bits(rm, MT6359_AUDENC_ANA_CON18,
				   BIT(RG_EINT0CONFIGACCDET_SFT) |
				   BIT(RG_EINT0HIRENB_SFT), 0);
		regmap_update_bits(rm, MT6359_AUD_TOP_CKPDN_CON0,
				   BIT(RG_ACCDET_CK_PDN_SFT),
				   BIT(RG_ACCDET_CK_PDN_SFT));
		g_ctx.accdet_on = false;
		pr_info("mt6359_begonia: ACCDET EINT0 disabled\n");
		return;
	}

	/* Exact upstream mt6359-accdet.c init for begonia stock DTBO:
	 * eint_detect_mode=4, eint_use_ext_res=4, mic_mode=2,
	 * headset-mode-setting=<0x500 0x500 1 0x1f0 ... 4 1 5 3 3 7 0xe>
	 */
	regmap_update_bits(rm, MT6359_AUD_TOP_CKPDN_CON0,
			   BIT(RG_ACCDET_CK_PDN_SFT), 0);
	usleep_range(200, 300);

	/* Sequence init + soft reset */
	regmap_update_bits(rm, MT6359_ACCDET_CON1,
			   BIT(ACCDET_SEQ_INIT_SFT), BIT(ACCDET_SEQ_INIT_SFT));
	msleep(2);
	regmap_update_bits(rm, MT6359_ACCDET_CON1,
			   BIT(ACCDET_SEQ_INIT_SFT), 0);
	msleep(1);

	/* EINT debounces from stock DTBO */
	regmap_write(rm, MT6359_ACCDET_CON14, 0x7335);
	regmap_write(rm, MT6359_ACCDET_CON15, 0x000e);

	regmap_update_bits(rm, MT6359_AUD_TOP_RST_CON0,
			   BIT(RG_ACCDET_RST_SFT), BIT(RG_ACCDET_RST_SFT));
	regmap_update_bits(rm, MT6359_AUD_TOP_RST_CON0,
			   BIT(RG_ACCDET_RST_SFT), 0);

	/* PWM timing */
	regmap_write(rm, MT6359_ACCDET_CON3, 0x0500 - 1);
	regmap_write(rm, MT6359_ACCDET_CON4, 0x0500 - 1);
	regmap_write(rm, MT6359_ACCDET_CON5, (1 << 15) | 0x1f0);

	/* DCC mode 2 (matches begonia stock accdet-mic-mode = 2) */
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON18,
			   RG_ACCDET_MODE_ANA11_MODE2,
			   RG_ACCDET_MODE_ANA11_MODE2);
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON19, 0x3 << 12, 0x3 << 12);

	/* Analog EINT0 init (mode 4, 0.25uA current detect, ESD on) */
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON20,
			   BIT(RG_EINT0EN_SFT), BIT(RG_EINT0EN_SFT));
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON21,
			   BIT(8) | 0x3, BIT(8) | 0x3);
	regmap_update_bits(rm, MT6359_AFE_NCP_CFG2,
			   BIT(RG_NCP_PDDIS_EN_SFT), BIT(RG_NCP_PDDIS_EN_SFT));
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON19, 0xf << 4, 0);

	/* Digital EINT0 HW mode init */
	regmap_write(rm, MT6359_ACCDET_CON6, (4 << 4) | 1);
	regmap_write(rm, MT6359_ACCDET_CON19, ACCDET_EINT0_STABLE_VAL);
	regmap_update_bits(rm, MT6359_ACCDET_CON18,
			   0x7 << ACCDET_EINT_M_PLUG_IN_NUM_SFT,
			   BIT(ACCDET_EINT_M_PLUG_IN_NUM_SFT));
	regmap_write(rm, MT6359_ACCDET_CON20, 0x0100);
	regmap_update_bits(rm, MT6359_ACCDET_CON1, BIT(12), 0);
	regmap_write(rm, MT6359_ACCDET_CON2, 0x0067);
	regmap_update_bits(rm, MT6359_ACCDET_CON1,
			   BIT(ACCDET_EINT0_INVERTER_SW_EN_SFT),
			   BIT(ACCDET_EINT0_INVERTER_SW_EN_SFT));

	/* Clear any stale EINT0 IRQ latch */
	regmap_update_bits(rm, MT6359_ACCDET_CON18,
			   BIT(ACCDET_EINT0_IRQ_CLR_SFT),
			   BIT(ACCDET_EINT0_IRQ_CLR_SFT));
	usleep_range(200, 300);
	regmap_update_bits(rm, MT6359_ACCDET_CON18,
			   BIT(ACCDET_EINT0_IRQ_CLR_SFT), 0);

	g_ctx.accdet_on = true;
	pr_info("mt6359_begonia: ACCDET EINT0 enabled (HW mode 4, ext_res=4)\n");
}

static int param_set_accdet_en(const char *val, const struct kernel_param *kp)
{
	bool en;
	int ret = kstrtobool(val, &en);

	if (ret)
		return ret;
	mutex_lock(&g_ctx.lock);
	accdet_eint0_init(en);
	mutex_unlock(&g_ctx.lock);
	return 0;
}

static int param_get_accdet_en(char *buf, const struct kernel_param *kp)
{
	return sysfs_emit(buf, "%d\n", g_ctx.accdet_on ? 1 : 0);
}

static const struct kernel_param_ops accdet_en_ops = {
	.set = param_set_accdet_en,
	.get = param_get_accdet_en,
};
module_param_cb(accdet_en, &accdet_en_ops, NULL, 0644);
MODULE_PARM_DESC(accdet_en, "Enable MT6359 ACCDET EINT0 jack detection (0/1)");

static int jack_invert;
module_param(jack_invert, int, 0644);
MODULE_PARM_DESC(jack_invert, "Invert jack_plugged polarity (0/1)");

static int param_get_jack_raw(char *buf, const struct kernel_param *kp)
{
	struct regmap *rm = g_ctx.regmap;
	unsigned int c1 = 0, c18 = 0, c20 = 0, c25 = 0, c26 = 0, c27 = 0;
	unsigned int a18 = 0, a20 = 0, ck = 0;

	if (!rm)
		return sysfs_emit(buf, "uninit\n");
	regmap_read(rm, MT6359_AUD_TOP_CKPDN_CON0, &ck);
	regmap_read(rm, MT6359_AUDENC_ANA_CON18, &a18);
	regmap_read(rm, MT6359_AUDENC_ANA_CON20, &a20);
	regmap_read(rm, MT6359_ACCDET_CON1, &c1);
	regmap_read(rm, MT6359_ACCDET_CON18, &c18);
	regmap_read(rm, MT6359_ACCDET_CON20, &c20);
	regmap_read(rm, MT6359_ACCDET_CON25, &c25);
	regmap_read(rm, MT6359_ACCDET_CON26, &c26);
	regmap_read(rm, MT6359_ACCDET_CON27, &c27);

	return sysfs_emit(buf,
		"ck=0x%04x a18=0x%04x a20=0x%04x c1=0x%04x c18=0x%04x c20=0x%04x c25=0x%04x c26=0x%04x c27=0x%04x mem=%u cur=%u sam=%u st=%u cmp=%u cmpm=%u\n",
		ck, a18, a20, c1, c18, c20, c25, c26, c27,
		(c26 >> ACCDET_EINT0_MEM_IN_SFT) & ACCDET_EINT0_MEM_IN_MASK,
		(c26 >> ACCDET_EINT0_CUR_IN_SFT) & ACCDET_EINT0_CUR_IN_MASK,
		(c26 >> 4) & 0x3,
		(c26 >> 8) & 0x7,
		(c26 >> 1) & 0x1,
		c26 & 0x1);
}

static const struct kernel_param_ops jack_raw_ops = {
	.get = param_get_jack_raw,
};
module_param_cb(jack_raw, &jack_raw_ops, NULL, 0444);
MODULE_PARM_DESC(jack_raw, "Raw MT6359 ACCDET EINT0/EINT1 registers");

static int param_get_jack_plugged(char *buf, const struct kernel_param *kp)
{
	unsigned int c26 = 0, cmp;
	int plugged;

	if (!g_ctx.regmap || !g_ctx.accdet_on)
		return sysfs_emit(buf, "-1\n");

	regmap_read(g_ctx.regmap, MT6359_ACCDET_CON26, &c26);
	/* Verified live on xiaomi-begonia:
	 *   P2 connected:    c26=0x2001 -> AD_EINT0CMPOUT (bit 1) = 0
	 *   P2 disconnected: c26=0x2003 -> AD_EINT0CMPOUT (bit 1) = 1
	 */
	cmp = (c26 >> 1) & 0x1;
	plugged = (cmp == 0) ? 1 : 0;
	if (jack_invert)
		plugged = !plugged;
	return sysfs_emit(buf, "%d\n", plugged);
}

static const struct kernel_param_ops jack_plugged_ops = {
	.get = param_get_jack_plugged,
};
module_param_cb(jack_plugged, &jack_plugged_ops, NULL, 0444);
MODULE_PARM_DESC(jack_plugged, "3.5mm jack state: 1=plugged, 0=unplugged, -1=accdet off");

static int mtkaif_phase = 12;
module_param(mtkaif_phase, int, 0644);
MODULE_PARM_DESC(mtkaif_phase, "MT6359 AUDIO_DIG_CFG (0x23e4) phase for MISO0/MISO1 (0..42, verified: 12)");

static unsigned int mic_bias_cfg = 0x0021; /* 0x0021=DCC 1.9V, 0x7721=DCC_ECM_DIFF 1.9V */
module_param(mic_bias_cfg, uint, 0644);
MODULE_PARM_DESC(mic_bias_cfg, "MT6359 AUDENC_ANA_CON15/17 value for MICBIAS0/2");

static unsigned int mic_gain_l; /* 0=+0dB (verified zero-clip, -93 dBFS floor!) */
module_param(mic_gain_l, uint, 0644);
MODULE_PARM_DESC(mic_gain_l, "MT6359 PGA_L (AIN0 bottom mic) gain index 0..4 (default: 0 = +0dB)");

static unsigned int mic_gain_r;
module_param(mic_gain_r, uint, 0644);
MODULE_PARM_DESC(mic_gain_r, "MT6359 PGA_R (AIN2 top mic) gain index 0..4 (default: 0 = +0dB)");

static unsigned int mic_l_insel = 1; /* AUDENC_ANA_CON0[7:6]: 1=AIN0, 0=none, 2=AIN1, 3=AIN3 */
module_param(mic_l_insel, uint, 0644);
MODULE_PARM_DESC(mic_l_insel, "MT6359 PGA_L input mux [7:6] (default: 1 = AIN0)");

static unsigned int mic_r_insel = 1; /* AUDENC_ANA_CON1[7:6] */
module_param(mic_r_insel, uint, 0644);
MODULE_PARM_DESC(mic_r_insel, "MT6359 PGA_R input mux [7:6] (default: 1 = AIN2)");

static unsigned int mic_ana_extra = 0x5000; /* bits [15:11] of AUDENC_ANA_CON0/1 */
module_param(mic_ana_extra, uint, 0644);
MODULE_PARM_DESC(mic_ana_extra, "MT6359 AUDENC_ANA_CON0/1 upper bits [15:11] (default: 0x5000)");

static void mic_analog_power(bool on)
{
	struct regmap *rm = g_ctx.regmap;

	if (!rm)
		return;

	if (!on) {
		regmap_write(rm, MT6359_AUDENC_ANA_CON0, 0x0000);
		regmap_write(rm, MT6359_AUDENC_ANA_CON1, 0x0000);
		regmap_write(rm, MT6359_AUDENC_ANA_CON15, 0x0000);
		regmap_write(rm, MT6359_AUDENC_ANA_CON17, 0x0000);
		regmap_update_bits(rm, MT6359_AUDENC_ANA_CON5, 0x007f, 0x0000);
		regmap_update_bits(rm, MT6359_AFE_UL_SRC_CON0_L, BIT(0), 0);
		regmap_update_bits(rm, MT6359_AFE_AUD_PAD_TOP, 0xff00, 0x3000);
		regmap_update_bits(rm, MT6359_AUDIO_TOP_CON0, BIT(5), BIT(5));
		regmap_write(rm, MT6359_GPIO_MODE3_CLR, 0x0e00);
		regmap_write(rm, MT6359_GPIO_MODE4_CLR, 0x003f);
		regmap_update_bits(rm, MT6359_GPIO_DIR0, 0x7 << 13, 0);
		regmap_update_bits(rm, MT6359_GPIO_DIR1, 0x3 << 0, 0);
		g_ctx.mic_on = false;
		pr_info("mt6359_begonia: analog UL mic disabled\n");
		return;
	}

	/* 1. Capture MTKAIF MISO GPIOs */
	regmap_write(rm, MT6359_GPIO_MODE3_CLR, 0x0e00);
	regmap_write(rm, MT6359_GPIO_MODE3_SET, 0x0200);
	regmap_write(rm, MT6359_GPIO_MODE4_CLR, 0x003f);
	regmap_write(rm, MT6359_GPIO_MODE4_SET, 0x0009);

	/* 2. Common clocks & global bias */
	regmap_update_bits(rm, MT6359_DCXO_CW12, BIT(RG_XO_AUDIO_EN_M_SFT),
			   BIT(RG_XO_AUDIO_EN_M_SFT));
	regmap_update_bits(rm, MT6359_AUDDEC_ANA_CON13,
			   BIT(RG_AUDGLB_PWRDN_VA32_SFT), 0);
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON23,
			   BIT(RG_CLKSQ_EN_SFT), BIT(RG_CLKSQ_EN_SFT));
	regmap_update_bits(rm, MT6359_AUD_TOP_CKPDN_CON0, 0x0066, 0x0000);
	usleep_range(250, 300);

	/* 3. Un-gate AFE + ADC digital blocks */
	regmap_update_bits(rm, MT6359_AUDIO_TOP_CON0,
			   BIT(7) | BIT(5) | BIT(2) | BIT(0), 0);
	usleep_range(250, 300);

	/* 4. MTKAIF TX format & FIFO enable (MT6359_MTKAIF_PROTOCOL_2_CLK_P2 — exact Begonia factory!) */
	regmap_write(rm, MT6359_AFE_MTKAIF_MUX_CFG, (1 << 2) | 0); /* CH1=UL1_CH1, CH2=UL1_CH2 */
	regmap_update_bits(rm, MT6359_AUDIO_DIG_CFG, 0x7f7f,
			   ((mtkaif_phase & 0x7f) << 8) | (mtkaif_phase & 0x7f));
	regmap_update_bits(rm, MT6359_AFE_ADDA_MTKAIF_CFG0, 0xffff, 0x0210);
	regmap_update_bits(rm, MT6359_AFE_AUD_PAD_TOP, 0xff00, 0x3800);
	regmap_update_bits(rm, MT6359_AFE_AUD_PAD_TOP, 0xff00, 0x3900);
	regmap_update_bits(rm, MT6359_AFE_UL_DL_CON0, BIT(AFE_ON_SFT), BIT(AFE_ON_SFT));
	regmap_write(rm, MT6359_AFE_UL_SRC_CON0_H, 0x0000); /* AMIC */
	regmap_update_bits(rm, MT6359_AFE_UL_SRC_CON0_L, BIT(0), BIT(0));

	/* 5. ADC CLKGEN (6.5 MHz) */
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON5, 0x007f,
			   BIT(0) | (1 << 5));

	/* 6. MICBIAS0 = 1.9V normal power (plus MICBIAS2 = 1.9V for top mic AIN2) */
	regmap_write(rm, MT6359_AUDENC_ANA_CON14, 0x0004);
	regmap_write(rm, MT6359_AUDENC_ANA_CON15, mic_bias_cfg);
	regmap_write(rm, MT6359_AUDENC_ANA_CON17, mic_bias_cfg);

	/* 7. PGA_L (AIN0 bottom mic) & PGA_R (AIN2 top mic) + ADC_L/R */
	regmap_write(rm, MT6359_AUDENC_ANA_CON0,
		     BIT(0) | BIT(2) | ((mic_l_insel & 0x3) << 6) |
		     ((mic_gain_l & 0x7) << 8) | (mic_ana_extra & 0xf800));
	regmap_write(rm, MT6359_AUDENC_ANA_CON1,
		     BIT(0) | BIT(2) | ((mic_r_insel & 0x3) << 6) |
		     ((mic_gain_r & 0x7) << 8) | (mic_ana_extra & 0xf800));
	usleep_range(150, 200);
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON0, BIT(2) | BIT(1), BIT(1));
	regmap_update_bits(rm, MT6359_AUDENC_ANA_CON1, BIT(2) | BIT(1), BIT(1));

	g_ctx.mic_on = true;
	pr_info("mt6359_begonia: analog UL mic enabled (L=in%u/+%udB R=in%u/+%udB extra=%#x)\n",
		mic_l_insel & 0x3, (mic_gain_l & 0x7) * 6,
		mic_r_insel & 0x3, (mic_gain_r & 0x7) * 6,
		mic_ana_extra & 0xf800);
}

static int param_set_mic_en(const char *val, const struct kernel_param *kp)
{
	bool en;
	int ret = kstrtobool(val, &en);

	if (ret)
		return ret;
	mutex_lock(&g_ctx.lock);
	mic_analog_power(en);
	mutex_unlock(&g_ctx.lock);
	return 0;
}

static int param_get_mic_en(char *buf, const struct kernel_param *kp)
{
	return sysfs_emit(buf, "%d\n", g_ctx.mic_on ? 1 : 0);
}

static const struct kernel_param_ops mic_en_ops = {
	.set = param_set_mic_en,
	.get = param_get_mic_en,
};
module_param_cb(mic_en, &mic_en_ops, NULL, 0644);
MODULE_PARM_DESC(mic_en, "Enable MT6359 analog dual microphones (AIN0+AIN2 -> UL1)");

static int __init mt6359_begonia_init(void)
{
	struct device *dev;
	struct mt6397_chip *chip;

	mutex_init(&g_ctx.lock);
	g_ctx.hp_gain = valid_gain(hp_gain_param) ? hp_gain_param : DL_GAIN_0DB;
	g_ctx.rcv_gain = valid_gain(rcv_gain_param) ? rcv_gain_param : DL_GAIN_0DB;

	dev = bus_find_device_by_name(&platform_bus_type, NULL, "1000d000.pwrap:pmic");
	if (!dev) {
		pr_err("mt6359_begonia: 1000d000.pwrap:pmic not found\n");
		return -ENODEV;
	}
	chip = dev_get_drvdata(dev);
	if (!chip || IS_ERR_OR_NULL(chip->regmap)) {
		put_device(dev);
		pr_err("mt6359_begonia: parent MT6397 regmap unavailable\n");
		return -ENODEV;
	}

	g_ctx.pmic_dev = dev;
	g_ctx.regmap = chip->regmap;
	g_ctx.vaud18 = regulator_get_optional(dev, "vaud18");
	if (IS_ERR(g_ctx.vaud18)) {
		pr_info("mt6359_begonia: vaud18 optional lookup=%ld (DT always-on)\n",
			PTR_ERR(g_ctx.vaud18));
		g_ctx.vaud18 = NULL;
	}

	dump_regs("probe-initial");

	if (strcmp(initial_mode, "off") != 0)
		param_set_mode(initial_mode, NULL);

	mutex_lock(&g_ctx.lock);
	accdet_eint0_init(true);
	mutex_unlock(&g_ctx.lock);

	return 0;
}

static void __exit mt6359_begonia_exit(void)
{
	mutex_lock(&g_ctx.lock);
	mic_analog_power(false);
	accdet_eint0_init(false);
	mutex_unlock(&g_ctx.lock);
	apply_mode(MODE_OFF);
	if (g_ctx.vaud18)
		regulator_put(g_ctx.vaud18);
	if (g_ctx.pmic_dev)
		put_device(g_ctx.pmic_dev);
}

module_init(mt6359_begonia_init);
module_exit(mt6359_begonia_exit);

MODULE_AUTHOR("PedrinSEP / Antigravity");
MODULE_DESCRIPTION("Minimal MT6359 headphone/earpiece analog driver for xiaomi-begonia");
MODULE_LICENSE("GPL");
