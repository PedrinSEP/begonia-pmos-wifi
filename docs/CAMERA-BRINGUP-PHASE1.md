# Plano de Bring-up da Câmera — Fase 1 (`seninf` + `camsv` + `ov8856`)

> **Alvo:** Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785, kernel mainline `6.16.4`)  
> **Objetivo da Fase 1:** Captura RAW via DMA em `/dev/video0` a partir do sensor ultrawide **`ov8856` (`i2c7 @0x10`)** — sem depender do ISP completo (`imgsys`) — suficiente para decodificação direta de **QR Code (`zbar`)** ou pipeline `libcamera` `Simple`.

---

## 1. Mapa de Hardware Confirmado

### 1.1 Sensor alvo: `ov8856` (`cam2` / `camera_main_two`)
Extraído de `/tmp/stock-dtbo.dts` (`fragment@24`, `fragment@26`, `fragment@52`, `fragment@53`) e verificado em `include/dt-bindings/pinctrl/mediatek,mt6785-pinfunc.h`:

| Recurso | Valor / Pino | Fonte |
|---|---|---|
| Barramento I2C do sensor | `i2c7` (`i2c@1101a000`, `clock-frequency = 400 kHz`, `GIC_SPI 112`) | `fragment@26` / `mt6785.dtsi` |
| Endereço I2C | `0x10` (`camera_main_two@10`; AF `@0x0c`, EEPROM `@0x50`) | `fragment@26` |
| PMIC LDO externo | `subpmic_ldo@64` no **`i2c5`** (`fragment@24`, junto a `subpmic@34`, `subpmic_pmic@1a`) | `fragment@24` |
| Regulator `vcamio` | `mt_pmic_vcamio_ldo_reg` (`cam2_vcamio-supply`) | `fragment@53` |
| `MCLK` (`cam2_mclk`) | **GPIO 121** — `PINMUX_GPIO121__FUNC_CMMCLK3` (`0x7901`), drive 2/4/6/8 mA; off = `0x7900` | `fragment@52` |
| `RESET` (`cam2_rst`) | **GPIO 125** — `PINMUX_GPIO125__FUNC_GPIO125` (`0x7d00`) | `fragment@52` |
| `PDN` / LDO EN (`cam2_pdn`) | **GPIO 123** — `PINMUX_GPIO123__FUNC_GPIO123` (`0x7b00`) *(compartilhado no DTBO com `camera2_vcama` e `camera2_vcamd`)* | `fragment@52` |
| MIPI Switch (`cam_mipi_switch_sel`) | **GPIO 94** — `PINMUX_GPIO94__FUNC_GPIO94` (`0x5e00`) | `fragment@52` |

> **Atenção (`GPIO 123`):** No DTBO stock, `camera2_pdn`, `camera2_vcama` e `camera2_vcamd` apontam todos para `gpio123` (`0x7b00`). Validar no hardware/esquema se `gpio123` habilita o rail de alimentação ou `PWDN` do módulo ultrawide antes de assumir independência.

### 1.2 Blocos SoC: `camsys`, `seninf`, `camsv`, `mipi_rx` e `larb6`
Endereços e IRQs confirmados entre `mt6785.dtsi` (`6.16.4`) e o downstream `xiaomi-begonia-dev/android_kernel_xiaomi_mt6785` (branch `fifteen`, `arch/arm64/boot/dts/mediatek/mt6785.dts` e `drivers/misc/mediatek/imgsensor/src/mt6785/seninf/seninf_cfg.h`):

| Bloco | Base física | Tamanho | IRQ | Status no `6.16.4` |
|---|---|---|---|---|
| `camsys` (clock-controller) | `0x1a000000` | `0x1000` | — | Já existe em `mt6785.dtsi` |
| `larb6` (SMI CAM) | `0x1a001000` | `0x1000` | `GIC_SPI 272` (downstream) | Já existe em `mt6785.dtsi` |
| `smi_larb7` | `0x1a002000` | `0x1000` | `GIC_SPI 287` (downstream) | Ausente em `mt6785.dtsi` |
| `seninf_top` / `seninf1..5` | `0x1a040000` | `0xA000` (`seninf1..5` em `+0x0000..+0x4000`, `seninf6_csi2` em `+0x5000`) | — | Ausente em `mt6785.dtsi` |
| `mipi_rx_ana_csi0a..2b` | `0x11c80000` | `0xC000` (janelas de `0x1000` em `0x11c80000..0x11c85000`) | — | Ausente em `mt6785.dtsi` |
| `camsv1` (`CAMSV0/1`) | `0x1a050000` | `0x1000` | `GIC_SPI 279` | Ausente em `mt6785.dtsi` |
| `camsv2` | `0x1a051000` | `0x1000` | `GIC_SPI 280` | Ausente em `mt6785.dtsi` |
| `camsv3` | `0x1a052000` | `0x1000` | `GIC_SPI 281` | Ausente em `mt6785.dtsi` |
| `camsv4` | `0x1a053000` | `0x1000` | `GIC_SPI 282` | Ausente em `mt6785.dtsi` |
| `camsv5` / `camsv6` | `0x1a054000` / `0x1a055000` | `0x1000` cada | — | Ausente em `mt6785.dtsi` |
| `iommu` (M4U) | `0x10220000` | — | — | Já existe em `mt6785.dtsi` (`&iommu`) |

### 1.3 Clocks, Power Domains e Portas IOMMU já presentes no `6.16.4`
Verificado em `include/dt-bindings/clock/mediatek,mt6785-clk.h`, `mediatek,mt6785-power.h` e `mediatek,mt6785-memory-port.h`:

- **Power domain:** `MT6785_POWER_DOMAIN_CAM` (`1`), já ligado ao `larb6`. (`MT6785_POWER_DOMAIN_ISP` = `3` apenas se `imgsys` for usado no futuro.)
- **Clocks `camsys`:** `CLK_CAM_LARB6` (0), `CLK_CAM_LARB7` (1), `CLK_CAM_GALS` (2), `CLK_CAM_MAIN` (3), `CLK_CAM_TG` (4), `CLK_CAM_SENINF` (5), `CLK_CAM_SV0` (6), `CLK_CAM_SV1` (7).
- **Clocks `topckgen` para SENINF/MCLK:** `CLK_TOP_CAM` (68), `CLK_TOP_SENINF0` (97), `CLK_TOP_SENINF1` (98), `CLK_TOP_SENINF2` (99), `CLK_TOP_CAMTG1..4` (76..79), `CLK_TOP_CAMTG5` (114), `CLK_TOP_UNIVPLL_192M_D4/D8/D16/D32` (31..34).
- **Clocks `i2c7`:** `CLK_INFRA_I2C_AP`, `CLK_INFRA_AP_DMA` (já no nó `i2c7` em `mt6785.dtsi`).
- **Portas M4U (`larb6`):** `M4U_PORT_CAM_IMGO` (`MTK_M4U_ID(6, 0)`), `M4U_PORT_CAM_RRZO` (`MTK_M4U_ID(6, 1)`).

### 1.4 Arquivos de referência no downstream (`xiaomi-begonia-dev/android_kernel_xiaomi_mt6785`, branch `fifteen`)
- `drivers/misc/mediatek/imgsensor/src/mt6785/seninf/`: `Makefile`, `seninf_cfg.h`, `seninf_clk.c`, `seninf_clk.h` (e implementação comum em `drivers/misc/mediatek/imgsensor/src/common/v1_1/`).
- `drivers/misc/mediatek/cameraisp/src/mt6785/`: `Makefile`, `camera_isp.c`, `cam_qos.c`, `inc/`.
- `arch/arm64/boot/dts/mediatek/mt6785.dts` (linhas ~1496–1524 e ~3966–4160).

---

## 2. Sequência Exata de Power-On do `ov8856` (Mainline `6.16.4`)

Conferido diretamente em `drivers/media/i2c/ov8856.c` (`ov8856_power_on`, `ov8856_power_off`, `ov8856_get_hwcfg`):

- **Compatible:** `"ovti,ov8856"`
- **Chip ID esperado:** `0x00885a` no registrador `0x300a`
- **Supplies obrigatórios (`ov8856_supply_names`):** `"dovdd"`, `"avdd"`, `"dvdd"`
- **Clock obrigatório:** `clock-names = "xvclk"`, `clock-frequency`
  - **Nota importante:** o driver mainline avisa se `xvclk != 19200000` (`OV8856_XVCLK_19_2`), mas não aborta o probe. No MT6785, o `CMMCLK3` normalmente opera em **24 MHz** ou **26 MHz** (`CLK_TOP_UNIVPLL_192M_D8` = 24 MHz).
- **GPIO `reset-gpios` (opcional, ativo-baixo em hardware):**
  - Em `ov8856_power_on()`: o driver seta valor lógico `1` → espera `1–2 ms` → habilita `dovdd/avdd/dvdd` → seta valor lógico `0` → espera `1.5–1.8 ms`.
  - Portanto, **usar `GPIO_ACTIVE_LOW`** no DT para que lógico `1` = pino físico LOW (em reset) e lógico `0` = pino físico HIGH (liberado do reset).
- **Ordem executada por `ov8856_power_on()`:**
  1. `clk_prepare_enable(xvclk)` (MCLK no GPIO 121)
  2. `reset_gpio = 1` (pino físico LOW) + `usleep_range(1000, 2000)`
  3. `regulator_bulk_enable(dovdd, avdd, dvdd)`
  4. `reset_gpio = 0` (pino físico HIGH) + `usleep_range(1500, 1800)`
- **Ordem executada por `ov8856_power_off()`:**
  1. `reset_gpio = 1` (pino físico LOW)
  2. `regulator_bulk_disable(dovdd, avdd, dvdd)`
  3. `clk_disable_unprepare(xvclk)`
- **Endpoint CSI-2 obrigatório (`ov8856_get_hwcfg()`):**
  - `data-lanes`: 2 ou 4 lanes (`<1 2>` ou `<1 2 3 4>`).
  - `link-frequencies`: **obrigatório listar ambas** as frequências suportadas (`720000000` e `360000000` Hz — o loop em `ov8856.c:2339-2352` falha com `-EINVAL` se qualquer uma das duas faltar).
- **Observação sobre `pwdn-gpios`:** o `ov8856.c` mainline `6.16.4` **não** lê `pwdn-gpios`. Se `gpio123` for necessário para tirar o módulo de power-down (ou habilitar alimentação), modelá-lo temporariamente como `regulator-fixed` (por exemplo, ligado a `dvdd-supply` ou `avdd-supply`) ou adicionar suporte mínimo no patch do driver.

---

## 3. Esqueleto de Device Tree (Snippet para Fase 1)

> **Nota:** Esqueleto de referência baseado em `mt6785.dtsi` + DTBO stock. Os reguladores `vcamd`/`vcama` (`subpmic_ldo@64` em `i2c5`) precisam ser confirmados/expostos antes de sair do teste com `regulator-fixed` dummy/GPIO.

```dts
&pio {
	cam2_mclk_on: cam2-mclk-on {
		pins-cmd-dat {
			pinmux = <PINMUX_GPIO121__FUNC_CMMCLK3>;
			drive-strength = <2>; /* 6 mA, compatível com DTBO stock */
		};
	};

	cam2_mclk_off: cam2-mclk-off {
		pins-cmd-dat {
			pinmux = <PINMUX_GPIO121__FUNC_GPIO121>;
			drive-strength = <1>;
		};
	};
};

&i2c7 {
	clock-frequency = <400000>;
	status = "okay";

	ov8856: camera@10 {
		compatible = "ovti,ov8856";
		reg = <0x10>;

		pinctrl-names = "default", "sleep";
		pinctrl-0 = <&cam2_mclk_on>;
		pinctrl-1 = <&cam2_mclk_off>;

		clocks = <&topckgen CLK_TOP_CAMTG3>; /* validar índice CMMCLK3 */
		clock-names = "xvclk";
		clock-frequency = <24000000>; /* ou 19200000 se suportado */

		reset-gpios = <&pio 125 GPIO_ACTIVE_LOW>;
		/* GPIO 123 (cam2_pdn/vcama/vcamd) e subpmic_ldo@64 em i2c5: */
		dovdd-supply = <&mt_pmic_vcamio_ldo_reg>; /* 1.8V */
		avdd-supply  = <&cam2_avdd_reg>;          /* 2.8V via subpmic_ldo@64 ou gpio123 */
		dvdd-supply  = <&cam2_dvdd_reg>;          /* 1.2V via subpmic_ldo@64 ou gpio123 */

		port {
			ov8856_ep: endpoint {
				remote-endpoint = <&seninf_csi_ep>;
				data-lanes = <1 2 3 4>; /* ajustar para <1 2> se hardware usar 2 lanes */
				link-frequencies = /bits/ 64 <720000000 360000000>;
			};
		};
	};
};

/* Nós mínimos do pipeline Fase 1 (sem imgsys) */
seninf: seninf@1a040000 {
	compatible = "mediatek,mt6785-seninf";
	reg = <0 0x1a040000 0 0xa000>,   /* SENINF top + seninf1..5 */
	      <0 0x11c80000 0 0xc000>;   /* mipi_rx_ana_csi0a..2b */
	reg-names = "seninf", "mipi_rx";
	clocks = <&camsys CLK_CAM_SENINF>,
		 <&topckgen CLK_TOP_SENINF0>,
		 <&topckgen CLK_TOP_SENINF1>,
		 <&topckgen CLK_TOP_SENINF2>;
	clock-names = "cam_seninf", "top_seninf0", "top_seninf1", "top_seninf2";
	power-domains = <&spm MT6785_POWER_DOMAIN_CAM>;
	status = "okay";

	ports {
		#address-cells = <1>;
		#size-cells = <0>;
		port@0 {
			reg = <0>;
			seninf_csi_ep: endpoint {
				remote-endpoint = <&ov8856_ep>;
				data-lanes = <1 2 3 4>;
			};
		};
		port@1 {
			reg = <1>;
			seninf_out_ep: endpoint {
				remote-endpoint = <&camsv1_in_ep>;
			};
		};
	};
};

camsv1: camsv@1a050000 {
	compatible = "mediatek,mt6785-camsv";
	reg = <0 0x1a050000 0 0x1000>;
	interrupts = <GIC_SPI 279 IRQ_TYPE_LEVEL_LOW>;
	clocks = <&camsys CLK_CAM_MAIN>,
		 <&camsys CLK_CAM_TG>,
		 <&camsys CLK_CAM_SV0>;
	clock-names = "cam_main", "cam_tg", "camsv";
	power-domains = <&spm MT6785_POWER_DOMAIN_CAM>;
	iommus = <&iommu M4U_PORT_CAM_IMGO>;
	status = "okay";

	port {
		camsv1_in_ep: endpoint {
			remote-endpoint = <&seninf_out_ep>;
		};
	};
};
```

---

## 4. Arquitetura Mínima: `seninf` → `camsv` → `/dev/video0`

Para evitar portar `imgsys` (ISP completo) nesta fase:

```
ov8856 (i2c7 @0x10, v4l2_subdev)
        │  MIPI CSI-2 D-PHY (RAW10 BGGR/RGGB)
        ▼
seninf@1a040000 + mipi_rx@11c80000 (v4l2_subdev)
        │  mux interno SENINF_MUX → CAMSV1
        ▼
camsv1@1a050000 (vb2_dma_contig + IOMMU larb6)
        │  IRQ GIC_SPI 279 (frame done)
        ▼
/dev/video0 (V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING)
```

### Etapas de implementação sugeridas
1. **Validar apenas I2C + power-on (Marco 1A):**
   - Habilitar `i2c5` (para inspecionar `subpmic_ldo@64`) e `i2c7` no DT.
   - Garantir probe do `ov8856` lendo chip ID `0x00885a` no `0x300a` (`dmesg | grep ov8856`).
   - Confirmar se `gpio94` (`cam_mipi_switch_sel`) precisa estar em `0` ou `1` para rotear a CSI do `ov8856` (e não da frontal/outra câmera).
2. **Driver mínimo `mt6785-seninf` (Marco 1B):**
   - Registrar `v4l2_subdev` com 2 pads (sink CSI-2, source CAMSV).
   - No `s_stream(1)`: ligar `power-domain CAM`, habilitar clocks, configurar `mipi_rx_ana_csi*` (termo/lane swap/settle time), habilitar `SENINF_CTRL` e rotear `SENINF_MUX` → `CAMSV1`.
3. **Driver mínimo `mt6785-camsv` (Marco 1C):**
   - Registrar `media_device`, `v4l2_device`, `v4l2_async_notifier` e `/dev/video0` (`vb2_dma_contig`).
   - Configurar `CAMSV_TG_SEN_MODE`, `CAMSV_TG_SEN_GRAB_PXL/LIN`, `CAMSV_IMGO_BASE_ADDR`, `CAMSV_IMGO_STRIDE`, `CAMSV_IMGO_XSIZE/YSIZE`, habilitar IRQ `279`.
   - Entregar buffers RAW10 empacotados (ou `SGRBG10`/`SBGGR10` 16-bit desempacotado se mais simples para debug) via `vb2_buffer_done()`.

---

## 5. Passos de Teste e Leitura de QR Code (`zbar`)

Após `/dev/video0` aparecer:

```sh
# 1. Inspecionar topologia e links Media Controller
media-ctl -p -d /dev/media0
v4l2-ctl -d /dev/video0 --list-formats-ext

# 2. Capturar 1 frame RAW (exemplo 1632x1224 ou 3264x2448, ajustar fmt ao modo ativo)
v4l2-ctl -d /dev/video0 \
  --set-fmt-video=width=1632,height=1224,pixelformat=BG10 \
  --stream-mmap --stream-count=1 --stream-to=/tmp/frame.raw

# 3. Verificar que o frame não está zerado / travado
ls -lh /tmp/frame.raw
od -An -tx1 -N64 /tmp/frame.raw

# 4. Converter RAW10/Bayer para PNG/PGM grayscale e decodificar QR Code
python3 - <<'EOF'
import numpy as np
from PIL import Image

w, h = 1632, 1224
# Para BG10 em 16-bit (little-endian), cada pixel ocupa 2 bytes:
data = np.fromfile('/tmp/frame.raw', dtype=np.uint16)[:w*h].reshape((h, w))
gray = (data >> 2).astype(np.uint8)  # 10-bit -> 8-bit para teste rápido de QR
Image.fromarray(gray, mode='L').save('/tmp/frame.png')
EOF

zbarimg --raw /tmp/frame.png
```

> **Dica:** Para QR Code no estágio inicial, **não é obrigatório debayer colorido** — um `shift >> 2` (10-bit → 8-bit grayscale) já entrega contraste suficiente para o `zbarimg` validar o pipeline de captura de ponta a ponta.

---

## 6. Critérios de Conclusão da Fase 1
- [ ] `ov8856` responde no `i2c7 @0x10` com chip ID `0x00885a`.
- [ ] `seninf` recebe pacotes CSI-2 sem erro de FIFO full / ECC.
- [ ] `camsv1` gera IRQ `279` a cada frame e entrega buffers não-nulos em `/dev/video0`.
- [ ] `zbarimg` decodifica um QR Code real a partir de `/tmp/frame.png`.
