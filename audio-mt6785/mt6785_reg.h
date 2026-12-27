/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Exact MT6785 AFE register map verified against
 * xiaomi-begonia-dev/android_kernel_xiaomi_mt6785 (sound/soc/mediatek/mt6785/).
 */

#ifndef _MT6785_REG_H_
#define _MT6785_REG_H_

#define MT6785_AFE_BASE_PHYS		0x11210000
#define MT6785_AFE_SIZE			0x1000
#define MT6785_AFE_SRAM_PHYS		0x11211000
#define MT6785_AFE_SRAM_SIZE		0x18000
#define MT6785_AFE_IRQ_SPI		184

/* Core clocks & control */
#define AUDIO_TOP_CON0			0x0000
#define AUDIO_TOP_CON1			0x0004
#define AFE_DAC_CON0			0x0010
#define   AFE_ON_SFT			0
#define   DL1_ON_SFT			4

/* Crossbar interconnections (outputs <- inputs) */
#define AFE_CONN0			0x0020 /* I2S3_CH1 */
#define AFE_CONN1			0x0024 /* I2S3_CH2 */
#define AFE_CONN3			0x002c /* ADDA_DL_CH1 */
#define AFE_CONN4			0x0030 /* ADDA_DL_CH2 */
#define   I_DL1_CH1			5
#define   I_DL1_CH2			6

/* I2S controllers */
#define AFE_I2S_CON1			0x0034
#define AFE_I2S_CON2			0x0038
#define AFE_I2S_CON3			0x0040 /* I2S3 output -> TFA9874 SmartPA */
#define   I2S_EN_SFT			0
#define   I2S4_WLEN_SFT			1
#define   I2S4_FMT_SFT			3
#define   I2S4_OUT_MODE_SFT		8
#define   I2S4_HD_EN_SFT		12

/* DL1 DMA memory interface */
#define AFE_DL1_CON0			0x004c
#define   DL1_HD_MODE_SFT		0
#define   DL1_NORMAL_MODE_SFT		5
#define   DL1_MONO_SFT			8
#define   DL1_PBUF_SIZE_SFT		12
#define   DL1_MINLEN_SFT		20
#define   DL1_MODE_SFT			24
#define AFE_DL1_BASE_MSB		0x0050
#define AFE_DL1_BASE			0x0054
#define AFE_DL1_CUR_MSB			0x0058
#define AFE_DL1_CUR			0x005c
#define AFE_DL1_END_MSB			0x0060
#define AFE_DL1_END			0x0064

/* ADDA (MT6359 codec interface) */
#define AFE_ADDA_DL_SRC2_CON0		0x0108
#define   DL_2_SRC_ON_TMP_CTL_PRE_SFT	0
#define   DL_2_GAIN_ON_CTL_PRE_SFT	1
#define   DL_2_VOICE_MODE_CTL_PRE_SFT	5
#define   DL_2_MUTE_CH2_OFF_CTL_PRE_SFT	11
#define   DL_2_MUTE_CH1_OFF_CTL_PRE_SFT	12
#define   DL_2_OUTPUT_SEL_CTL_SFT	24
#define   DL_2_INPUT_MODE_CTL_SFT	28
#define AFE_ADDA_DL_SRC2_CON1		0x010c
#define   DL_2_GAIN_CTL_PRE_SFT		16
#define AFE_ADDA_UL_DL_CON0		0x0124
#define   ADDA_AFE_ON_SFT		0
#define   AFE_ADDA_FIFO_AUTO_RST_SFT	29
#define AFE_ADDA_PREDIS_CON0		0x0260
#define AFE_ADDA_PREDIS_CON1		0x0264
#define AFE_ADDA_DL_SDM_DCCOMP_CON	0x0c50

/* IRQ0 controller */
#define AFE_IRQ_MCU_CON1		0x02e4
#define   IRQ0_MCU_MODE_SFT		0
#define AFE_IRQ_MCU_CNT0		0x0300
#define AFE_IRQ_MCU_CON0		0x03a0
#define   IRQ0_MCU_ON_SFT		0
#define AFE_IRQ_MCU_STATUS		0x03a4
#define AFE_IRQ_MCU_CLR			0x03a8
#define   IRQ0_MCU_CLR_SFT		0
#define AFE_IRQ_MCU_EN			0x03b4
#define   IRQ0_MCU_EN_SFT		0

/* Sample rate codes (mt6785-afe-control.c) */
#define MTK_AFE_RATE_8K			0
#define MTK_AFE_RATE_11K		1
#define MTK_AFE_RATE_12K		2
#define MTK_AFE_RATE_16K		4
#define MTK_AFE_RATE_22K		5
#define MTK_AFE_RATE_24K		6
#define MTK_AFE_RATE_32K		8
#define MTK_AFE_RATE_44K		9
#define MTK_AFE_RATE_48K		10
#define MTK_AFE_RATE_88K		11
#define MTK_AFE_RATE_96K		12
#define MTK_AFE_RATE_176K		13
#define MTK_AFE_RATE_192K		14

/* ADDA DL sample rate codes (mt6785-dai-adda.c) */
#define MTK_AFE_ADDA_DL_RATE_8K		0
#define MTK_AFE_ADDA_DL_RATE_11K	1
#define MTK_AFE_ADDA_DL_RATE_12K	2
#define MTK_AFE_ADDA_DL_RATE_16K	3
#define MTK_AFE_ADDA_DL_RATE_22K	4
#define MTK_AFE_ADDA_DL_RATE_24K	5
#define MTK_AFE_ADDA_DL_RATE_32K	6
#define MTK_AFE_ADDA_DL_RATE_44K	7
#define MTK_AFE_ADDA_DL_RATE_48K	8
#define MTK_AFE_ADDA_DL_RATE_96K	9
#define MTK_AFE_ADDA_DL_RATE_192K	10

/* MT6785 clk-dt IDs (include/dt-bindings/clock/mediatek,mt6785-clk.h) */
#define MT6785_CLK_AUD_AFE		0
#define MT6785_CLK_AUD_22M		1
#define MT6785_CLK_AUD_24M		2
#define MT6785_CLK_AUD_APLL2_TUNER	3
#define MT6785_CLK_AUD_APLL_TUNER	4
#define MT6785_CLK_AUD_ADC		6
#define MT6785_CLK_AUD_DAC		7
#define MT6785_CLK_AUD_I2S3		13
#define MT6785_CLK_INFRA_AUDIO		45
#define MT6785_CLK_INFRA_AUDIO_26M	54
#define MT6785_CLK_TOP_AUDIO		85
#define MT6785_CLK_TOP_AUDIO_INTBUS	86

#endif /* _MT6785_REG_H_ */
