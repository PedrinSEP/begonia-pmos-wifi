# `camera-mt6785` — Drivers Fase 1c–1j (SENINF + MIPI RX + CAMSV1 + Sub-PMIC `wl2866d`)

Drivers out-of-tree **safe-probe** das **Fases 1c–1j** de bring-up da câmera no **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785, kernel mainline `6.16.4`)**.

Referência principal: [`../docs/CAMERA-BRINGUP-PHASE1.md`](../docs/CAMERA-BRINGUP-PHASE1.md).

## Conteúdo
- `mt6785_seninf_camsv.c`: `platform_driver` (`GPL-2.0-only`) para `mediatek,mt6785-seninf` e `mediatek,mt6785-camsv`, com:
  - Hooks opcionais de `pm_runtime` (`DEFINE_RUNTIME_DEV_PM_OPS`) e lookup opcional de clocks via `devm_clk_get_optional` (`cam_seninf`, `top_seninf0..2`, `cam_main`, `cam_tg`, `camsv`, `cam_larb6`, `cam_gals`).
  - Esqueleto V4L2 (`v4l2_device` + `/dev/video*` com `querycap`/`enum_fmt`/`g_fmt`/`try_fmt`/`s_fmt` para `SBGGR10`/`SGRBG10`), isolado atrás de `register_v4l2=1`.
  - **Fase 1c — `v4l2_async_notifier`:** scaffold (`v4l2_async_nf_add_fwnode_remote`) protegido por `IS_ENABLED(CONFIG_V4L2_ASYNC)` e ativado apenas quando `register_v4l2=1` (e há endpoint DT ou `enable_hw=1`) para fazer binding do sensor `ov8856 @ i2c7 0x10`.
  - **Fase 1c/1e/1g/1h/1i/1j — `vb2_queue` / `vb2_dma_contig` + IRQ `camsv1` + MMIO `SENINF`/`MIPI_RX_ANA`/`CAMSV1`:** scaffold completo de captura DMA (`vb2_dma_contig_memops` ativo via `-DCONFIG_VIDEOBUF2_DMA_CONTIG_MODULE=1`), fila `active_buf` + `queued_list` protegida por `spinlock`, handler `devm_request_irq` (**read-to-clear** em `CAMSV_INT_STATUS +0x051c`, completando buffer apenas em `PASS1_DON_ST` / `SW_PASS1_DON_ST` e atualizando `CAMSV_IMGO_BASE_ADDR +0x0020`), helpers MMIO de `CAMSV1` (`mt6785_camsv1_sw_reset`, `mt6785_camsv1_hw_start`, `mt6785_camsv1_hw_stop`, `mt6785_camsv1_program_dma_addr`) e helpers **Fase 1j** de `SENINF` + `MIPI_RX_ANA` (`mt6785_seninf_hw_enable`, `mt6785_seninf_hw_disable`) chamados em torno de `hw_start()`/`hw_stop()`, **estritamente guardados por `if (!enable_hw || !priv->seninf_base) return;`** (com todas as máscaras de bits pendentes de dump ao vivo marcadas com `/* TODO: verify */`).
  - Zero acessos MMIO quando `enable_hw=0` (padrão).
- `wl2866d_begonia.c`: **Fase 1f/1h — driver regulador sub-PMIC LDO de câmera (`GPL-2.0-only`, `regmap_i2c` + `devm_regulator_register`)** para a família WL2866D / ET5907 (`i2c5` / `i2c@11016000`):
  - **Achado crítico da Fase 1h (`i2c5 @0x64` vs `@0x28`):** no `xiaomi-begonia`, `subpmic_ldo@64` (junto a `subpmic@34` e `subpmic_pmic@1a`) é o sub-dispositivo **MT6360 LDO** (`MT6360_LDO_SLAVEID=0x64`, `mt6360-regulator`), **NÃO** um WL2866D. O driver agora recusa `enable_hw=1` em `0x64` para proteger o MT6360. Um WL2866D/ET5907 real usa endereço 7-bit **`0x28`** (8-bit `0x50`/`0x51`) com `CHIP_ID` (`reg 0x00`) = `0x00` (WL2866D) ou `0x01` (ET5907).
  - Expõe os 4 rails `dvdd1`/`dvdd2` (`0,60 V–1,80 V`, passo `6 mV`) e `avdd1`/`avdd2` (`1,20 V–3,70 V`, passo `12,5 mV`) quando `enable_hw=1` em endereço válido (`0x28`).
  - Padrão seguro **`enable_hw=0`**: realiza apenas leitura de diagnóstico (`CHIP_ID`, `I_LIMIT`, `VOUT`, `LDO_EN`) no `dmesg` sem escrever no I2C.
- `mt6785-camera-draft.dtsi`: **rascunho de referência (Fase 1e/1i/1j)** dos nós DT (`ov8856`, `mipi_rx_ana`, `seninf`, `camsv1`, `i2c7_pins` e pinctrl) — **não aplicado ao `boot.img`**. Validado via **dry-run `dtc`** na Fase 1j contra `mt6785-xiaomi-begonia.dts` (corrigido `&soc` → `&{/soc}`, pois `mt6785.dtsi` define `soc` sem label; 0 erros e 0 warnings do snippet). Documenta que `i2c5 @0x64` (`subpmic_ldo@64`) é o **MT6360 LDO** sob `&mt6360_pmu` (`mt6360-regulator`), não `WL2866D` (que, se populado, fica em `0x28`), além de `&mt6359_vcamio_ldo_reg`, `i2c7_pins` (GPIO 198/199), `CLK_CAM_SV0` vs `CLK_CAM_SV1` e reset opcional `MT6785_TOPRGU_CAMSYS_RST`.
- `Makefile`: build Kbuild out-of-tree de `mt6785_seninf_camsv.ko` e `wl2866d_begonia.ko` com `ccflags-y += -DCONFIG_VIDEOBUF2_DMA_CONTIG_MODULE=1`.

## Comportamento seguro (parâmetros do módulo)
- **`enable_hw=0`, `register_v4l2=0` (padrão):** probe 100% seguro e sem efeitos colaterais (não toca em MMIO, clocks, power domains nem registra V4L2/`v4l2-async`/`vb2`).
- **`register_v4l2=1` (com `enable_hw=0`):** registra `/dev/video*` em modo software (sem tocar em hardware); `start_streaming` recusa captura com `-ENODEV` se `enable_hw=0`.
- **`enable_hw=1`:** obtém clocks opcionais, ativa `pm_runtime` (se houver `power-domain` no DT), executa stubs de diagnóstico CSI-2/SENINF e faz dump somente leitura das janelas MMIO (`seninf` `0x1a040000`, `mipi_rx_ana` `0x11c80000`, `camsv1` `0x1a050000`).

> **Aviso:** Só use `enable_hw=1` no aparelho depois que `MT6785_POWER_DOMAIN_CAM` e os clocks de `camsys`/`topckgen` estiverem configurados no DT. Ler blocos sem clock/energia pode causar SError.

## Status Fase 1d–1f (módulos standalone `6.16.4`)

Módulos compilados standalone contra o kernel `6.16.4` (`vermagic: 6.16.4 SMP preempt mod_unload aarch64`, 0 erros e 0 warnings de compilação):

| Módulo | `.ko.zst` (com debug) | `.stripped.ko.zst` (`--strip-debug`) | Local no `chroot_native` |
| --- | ---: | ---: | --- |
| `ov8856` (`ovti,ov8856`) | 176,2 KB (`176199 B`) | 8,3 KB (`8312 B`) | `/tmp/camera-phase1d/` |
| `videobuf2-dma-contig` | 138,2 KB (`138152 B`) | 6,2 KB (`6207 B`) | `/tmp/camera-phase1d/` |
| `mt6785_seninf_camsv` (`vb2_dma_contig_memops` + Fase 1j MMIO) | 657,6 KB (`.ko`) | 9,1 KB (`9,06 KiB`) | `/tmp/camera-mt6785/` |
| `wl2866d_begonia` (`dvdd1/2`, `avdd1/2`, `enable_hw=0`) | 398,2 KB (`.ko`) | 3,0 KB (`3,04 KiB`) | `/tmp/camera-mt6785/` |

- **Sub-PMIC LDO (`wl2866d_begonia.ko`):** construído do zero em `GPL-2.0-only` (já que o mainline `6.16.4` não possui driver `wl2866d`/`subpmic_ldo`), usando `CONFIG_REGMAP_I2C=y` e `CONFIG_REGULATOR=y` built-in.

## Compilação cruzada (chroot nativo pmbootstrap)
```sh
ARCH=arm64 CROSS_COMPILE=aarch64-alpine-linux-musl- \
  make -C /tmp/ksrc M=/tmp/camera-mt6785 KBUILD_MODPOST_WARN=1 modules
for m in mt6785_seninf_camsv wl2866d_begonia; do
  aarch64-alpine-linux-musl-strip --strip-debug /tmp/camera-mt6785/${m}.ko -o /tmp/camera-mt6785/${m}.stripped.ko
  zstd -f -19 /tmp/camera-mt6785/${m}.stripped.ko
done
```

## Verificação ao vivo via `i2cdetect` (não-destrutiva)

Antes de habilitar `enable_hw=1` em `wl2866d_begonia.ko` ou aplicar o DT de câmera, execute os comandos abaixo **somente leitura** no aparelho (`i2c-tools`) para confirmar os endereços reais no hardware sem escrever em nenhum registrador:

```sh
# 1. Confirmar numeração dos barramentos I2C (i2c5 = 11016000.i2c, i2c7 = 1101a000.i2c)
i2cdetect -l

# 2. Sondagem não-destrutiva no i2c5 (modo -r = SMBus Read Byte, sem Quick Write)
#    Procurar o sub-PMIC LDO wl2866d_begonia em 0x28 vs 0x64 (além de subpmic@34 / @1a)
i2cdetect -y -r 5

#    Leitura opcional somente leitura do CHIP_ID (reg 0x00) no endereço detectado (trocar 0x28 por 0x64 se aplicável)
i2cget -y 5 0x28 0x00

# 3. Sondagem não-destrutiva no i2c7 (sensor ultrawide ov8856 @ 0x10)
#    Nota: o ov8856 só responde em 0x10 após alimentação (DOVDD/AVDD/DVDD), MCLK (GPIO 121) e release de RESET (GPIO 125).
i2cdetect -y -r 7
```

> **Segurança:** Use sempre `-r` (leitura de byte) no `i2cdetect` e **nunca** execute `i2cset` nesta etapa. Se um dispositivo já estiver vinculado a um driver do kernel, o `i2cdetect` exibirá `UU` no endereço correspondente.

## Auditoria de Registradores — Fases 1h–1i (`MT6785` / `isp_50`)

Auditado diretamente contra `xiaomi-begonia-dev/android_kernel_xiaomi_mt6785` (`drivers/misc/mediatek/cameraisp/src/mt6785/inc/cam_regs.h`, `camera_isp.c` e `drivers/misc/mediatek/imgsensor/src/common/v1_1/seninf.c`):

- **CAMSV1 verificados literalmente (`camera_isp.c` / `cam_regs.h`):**
  - `CAMSV_IMGO_BASE_ADDR = 0x0020`, `CAMSV_FBC_IMGO_CTL1 = 0x0110`, `CAMSV_FBC_IMGO_CTL2 = 0x0114`
  - `CAMSV_TG_SEN_MODE = 0x0230` (`CMOS_EN = BIT(0)`), `CAMSV_VF_CON = 0x0234` (`VFDATA_EN = BIT(0)`), `CAMSV_TG_INTER_ST = 0x026c`, `CAMSV_TG_TIME_STAMP = 0x02a0`
  - `CAMSV_MODULE_EN = 0x0510` (`IMGO_EN = BIT(4)`), `CAMSV_INT_EN = 0x0518`, `CAMSV_INT_STATUS = 0x051c` (**read-to-clear**, `SV_SOF_INT_ST = BIT(7)`, `SV_HW_PASS1_DON_ST = BIT(10)`, `SV_SW_PASS1_DON_ST = BIT(20)`), `CAMSV_SW_CTL = 0x0520` (sequência de reset `0x4 -> 0x0 -> 0x1 -> poll == 0x3 -> 0x0`).
- **5 offsets CAMSV cruzados (Fase 1i):**
  - `CAMSV_IMGO_OFST_ADDR = 0x0028`, `CAMSV_IMGO_XSIZE = 0x0030`, `CAMSV_IMGO_YSIZE = 0x0034`, `CAMSV_IMGO_STRIDE = 0x0038`: confirmados pelo delta exato `-0x1000` em relação a `CAM_REG_IMGO_*` (`0x1020/0x1030/0x1034/0x103c`) em `cam_regs.h`.
  - `CAMSV_FMT_SEL = 0x0514`: programado pelo HAL userspace no Android stock (mantido somente leitura até validação de bitfields no hardware real).
- **SENINF verificados literalmente (`seninf.c`, base `0x1a040000`):**
  - `SENINF_TOP_MUX_CTRL_0 = 0x0010`, `SENINF_TOP_MUX_CTRL_1 = 0x0014`, `SENINF_CAM_MUX_CTRL1/2 = 0x0404/0x0408`
  - Por instância (`i=0..4`, passo `0x1000`): `SENINFx_CTRL = 0x0200`, `SENINFx_CSI2_CTRL = 0x0210`, `SENINFx_CSI2_EN = 0x0a00`, `SENINFx_CSI2_IRQ_STATUS = 0x0ac8` (W1C), `SENINFx_MUX_CTRL_0 = 0x0d00`.
  - `MIPI_RX_ANA` (`0x11c80000`, `0xc000`): janelas CDPHY `CSI0A..2B` com passo `0x1000` (habilitar bias/LDO + lanes `LNC0`/`LNRD0..3` + terminação HS antes de `SENINFx_CSI2_EN` e `SENINF_TOP_MUX_CTRL`).
- **Sub-PMIC (`i2c5`):** `0x64` (`subpmic_ldo@64`) é o **MT6360 LDO** sob `&mt6360_pmu` (`mt6360-regulator`), não WL2866D (`0x28`, `CHIP_ID = 0x00` WL2866D / `0x01` ET5907).

## Status Fase 1j (SENINF/CSI2 helpers + dry-run DTB)
- **`mt6785_seninf_camsv.c`:** adicionados `mt6785_seninf_hw_enable()` e `mt6785_seninf_hw_disable()` (sequência `MIPI_RX_ANA` bandgap core + `30 µs` + LPF → clear W1C `CSI2_IRQ_ST` `+0x0ac8` → `CSI2_CTRL` `+0x0210` enable/SW_RST → `SENINF_CTRL` `+0x0200` → `CSI2_EN` `+0x0a00` 2/4 lanes → `TOP_MUX_CTRL_0/1` `+0x0010/+0x0014` → `CAM_MUX_CTRL1/2` `+0x0404/+0x0408` → `MUX_CTRL_0` `+0x0d00`), estritamente guardados por `if (!enable_hw || !priv->seninf_base) return;` e com máscaras ainda não confirmadas em hardware marcadas com `/* TODO: verify */`.
- **Compilação cruzada (`6.16.4`, `KBUILD_MODPOST_WARN=1`):** `mt6785_seninf_camsv.ko` e `wl2866d_begonia.ko` compilados com **0 erros e 0 warnings de compilação**.
- **Dry-run `dtc` (`mt6785-camera-draft.dtsi`):** corrigido `&soc` → `&{/soc}`; compilação de teste em `/tmp/cam-dtb-dryrun/begonia-cam-dryrun.dtb` (sem tocar em `~/pmos-wifi-bat/boot-*.img`) concluída com **0 erros e 0 warnings** nos nós do draft.

## Próximos passos (Fase 1k — validação ao vivo e captura real)
1. **Verificação ao vivo no `i2c5` / `i2c7`:** executar `i2cdetect -y -r 5` e `i2cdetect -y -r 7` para confirmar se há WL2866D em `0x28` ou se `ov8856` usa apenas `mt6359_vcamio` + `&mt6360_pmu` / `GPIO 123`.
2. **Validar bitfields `/* TODO: verify */` + `CAMSV_IMGO_XSIZE/YSIZE/STRIDE`/`FMT_SEL`:** confirmar em dump ao vivo a janela `CSIxA` do `ov8856`, nibbles de `TOP_MUX_CTRL`/`CAM_MUX_CTRL`, polaridade de `GPIO 94`, `CLK_CAM_SV0` vs `CLK_CAM_SV1` e handoff `s_stream(1)` do `ov8856`.
3. **Validação ponta a ponta no aparelho:** aplicar DT revisado (overlay/DTB de teste), carregar `videobuf2-dma-contig.ko`, `ov8856.ko` e `mt6785_seninf_camsv.ko`, e capturar frame RAW para decodificação de QR Code (`zbarimg`).
