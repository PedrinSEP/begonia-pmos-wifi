# `camera-mt6785` — Drivers Fase 1c–1g (SENINF + MIPI RX + CAMSV1 + Sub-PMIC `wl2866d`)

Drivers out-of-tree **safe-probe** das **Fases 1c–1g** de bring-up da câmera no **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785, kernel mainline `6.16.4`)**.

Referência principal: [`../docs/CAMERA-BRINGUP-PHASE1.md`](../docs/CAMERA-BRINGUP-PHASE1.md).

## Conteúdo
- `mt6785_seninf_camsv.c`: `platform_driver` (`GPL-2.0-only`) para `mediatek,mt6785-seninf` e `mediatek,mt6785-camsv`, com:
  - Hooks opcionais de `pm_runtime` (`DEFINE_RUNTIME_DEV_PM_OPS`) e lookup opcional de clocks via `devm_clk_get_optional` (`cam_seninf`, `top_seninf0..2`, `cam_main`, `cam_tg`, `camsv`, `cam_larb6`, `cam_gals`).
  - Esqueleto V4L2 (`v4l2_device` + `/dev/video*` com `querycap`/`enum_fmt`/`g_fmt`/`try_fmt`/`s_fmt` para `SBGGR10`/`SGRBG10`), isolado atrás de `register_v4l2=1`.
  - **Fase 1c — `v4l2_async_notifier`:** scaffold (`v4l2_async_nf_add_fwnode_remote`) protegido por `IS_ENABLED(CONFIG_V4L2_ASYNC)` e ativado apenas quando `register_v4l2=1` (e há endpoint DT ou `enable_hw=1`) para fazer binding do sensor `ov8856 @ i2c7 0x10`.
  - **Fase 1c/1e/1g — `vb2_queue` / `vb2_dma_contig` + IRQ `camsv1`:** scaffold completo de captura DMA (`queue_setup`, `buf_prepare`, `buf_queue`, `start_streaming`/`stop_streaming`, `vb2_ioctl_*`, `vb2_fop_*`) compilado com `vb2_dma_contig_memops` ativo via `-DCONFIG_VIDEOBUF2_DMA_CONTIG_MODULE=1` no `Makefile`, fila `active_buf` + `queued_list` protegida por `spinlock`, handler `devm_request_irq` (guardado por `enable_hw=1 && irq > 0`, lê/limpa `CAMSV_INT_STATUS` e entrega buffers via `vb2_buffer_done(VB2_BUF_STATE_DONE)` com `sequence` e `timestamp`) e defines preliminares `CAMSV_IMGO_*` / `CAMSV_MODULE_EN` / `CAMSV_DMA_EN` / `CAMSV_INT_*` / `CAMSV_VF_CON` marcados com `TODO: verify vs MT6785 camsv_reg.h`.
  - Zero escritas MMIO no probe padrão (`enable_hw=0`, `register_v4l2=0`); escrita apenas em `CAMSV_INT_STATUS` dentro do handler de IRQ quando `enable_hw=1 && irq > 0`.
- `wl2866d_begonia.c`: **Fase 1f — driver regulador sub-PMIC LDO de câmera (`GPL-2.0-only`, `regmap_i2c` + `devm_regulator_register`)** para a família WL2866D / ET5907 (`i2c5` / `i2c@11016000`):
  - Expõe os 4 rails `dvdd1`/`dvdd2` (`0,60 V–1,80 V`, passo `6 mV`, cobrindo `1,05 V–1,35 V`) e `avdd1`/`avdd2` (`1,20 V–3,70 V`, passo `12,5 mV`, cobrindo `1,80 V–3,30 V`) no mapa padrão (`0x00` `CHIP_ID`, `0x02` `I_LIMIT`, `0x03..0x06` `VOUT`, `0x0e` máscara `LDO_EN`).
  - Compatíveis DT/I2C: `willsemi,wl2866d`, `etek,et5907` e `mediatek,subpmic_ldo`.
  - Padrão seguro **`enable_hw=0`**: realiza apenas leitura de diagnóstico (`CHIP_ID`, `I_LIMIT`, `VOUT`, `LDO_EN`) no `dmesg` sem escrever no I2C nem ligar rails inesperadamente; com `enable_hw=1` registra os 4 reguladores para consumidores de câmera (ex.: `ov8856`).
  - **Validação obrigatória em hardware:** confirmar endereço I2C real (`0x28` vs `0x64` do DTBO stock) e `CHIP_ID` (`0x00`) ao vivo no `i2c5` (`i2cdetect -y 5` / `dmesg`) antes de habilitar `enable_hw=1`.
- `mt6785-camera-draft.dtsi`: **rascunho de referência (Fase 1e)** dos nós DT (`ov8856`, `mipi_rx_ana`, `seninf`, `camsv1`, `i2c7_pins` e pinctrl) — **não aplicado ao `boot.img`**. Inclui correções da Fase 1d (`&mt6359_vcamio_ldo_reg`, `i2c7_pins` em GPIO 198/199, `drive-strength` `6`/`2`, documentação de `AVDD`/`DVDD`, `CLK_CAM_SV0` vs `CLK_CAM_SV1` e reset opcional `MT6785_TOPRGU_CAMSYS_RST`).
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
| `mt6785_seninf_camsv` (`vb2_dma_contig_memops` ativo) | 155,9 KB (`159650 B`) | 7,2 KB (`7330 B`) | `/tmp/camera-mt6785/` |
| `wl2866d_begonia` (`dvdd1/2`, `avdd1/2`, `enable_hw=0`) | 109,2 KB (`111782 B`) | 3,0 KB (`3043 B`) | `/tmp/camera-mt6785/` |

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

## Próximos passos (Fase 1h — verificação de offsets `camsv_reg.h` e captura real)
1. **Verificação ao vivo no `i2c5` / `i2c7`:** executar `i2cdetect -y -r 5` e `i2cdetect -y -r 7` e carregar `wl2866d_begonia.ko` em modo `enable_hw=0` para confirmar o endereço I2C exato (`0x28` vs `0x64`) e o `CHIP_ID` (`reg 0x00`) no `dmesg` antes de ligar os rails `AVDD`/`DVDD` (`enable_hw=1`).
2. **Confirmar offsets `CAMSV_*` em `camsv_reg.h`:** validar os offsets preliminares (`CAMSV_IMGO_*`, `CAMSV_MODULE_EN`, `CAMSV_DMA_EN`, `CAMSV_INT_*`, `CAMSV_VF_CON`) e habilitar a programação DMA/TG real em `start_streaming()`/`stop_streaming()` + IOMMU `larb6` (`M4U_PORT_CAM_IMGO`).
3. **Validação ponta a ponta no aparelho:** aplicar DT revisado (overlay/DTB de teste), confirmar polaridade de `GPIO 94` e `CLK_CAM_SV0` vs `CLK_CAM_SV1`, carregar `videobuf2-dma-contig.ko`, `wl2866d_begonia.ko`, `ov8856.ko` e `mt6785_seninf_camsv.ko`, e capturar frame RAW para decodificação de QR Code (`zbarimg`).
