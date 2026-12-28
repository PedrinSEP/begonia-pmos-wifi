# `camera-mt6785` — Driver Fase 1c–1e (SENINF + MIPI RX + CAMSV1)

Driver out-of-tree **safe-probe** das **Fases 1c–1e** de bring-up da câmera no **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785, kernel mainline `6.16.4`)**.

Referência principal: [`../docs/CAMERA-BRINGUP-PHASE1.md`](../docs/CAMERA-BRINGUP-PHASE1.md).

## Conteúdo
- `mt6785_seninf_camsv.c`: `platform_driver` (`GPL-2.0-only`) para `mediatek,mt6785-seninf` e `mediatek,mt6785-camsv`, com:
  - Hooks opcionais de `pm_runtime` (`DEFINE_RUNTIME_DEV_PM_OPS`) e lookup opcional de clocks via `devm_clk_get_optional` (`cam_seninf`, `top_seninf0..2`, `cam_main`, `cam_tg`, `camsv`, `cam_larb6`, `cam_gals`).
  - Esqueleto V4L2 (`v4l2_device` + `/dev/video*` com `querycap`/`enum_fmt`/`g_fmt`/`try_fmt`/`s_fmt` para `SBGGR10`/`SGRBG10`), isolado atrás de `register_v4l2=1`.
  - **Fase 1c — `v4l2_async_notifier`:** scaffold (`v4l2_async_nf_add_fwnode_remote`) protegido por `IS_ENABLED(CONFIG_V4L2_ASYNC)` e ativado apenas quando `register_v4l2=1` (e há endpoint DT ou `enable_hw=1`) para fazer binding do sensor `ov8856 @ i2c7 0x10`.
  - **Fase 1c/1e — `vb2_queue` / `vb2_dma_contig`:** scaffold completo de captura DMA (`queue_setup`, `buf_prepare`, `buf_queue`, `start_streaming`/`stop_streaming`, `vb2_ioctl_*`, `vb2_fop_*`) compilado com `vb2_dma_contig_memops` ativo via `-DCONFIG_VIDEOBUF2_DMA_CONTIG_MODULE=1` no `Makefile`.
  - Zero escritas MMIO inseguras (nem quando `enable_hw=0`, nem no scaffold atual com `enable_hw=1`).
- `mt6785-camera-draft.dtsi`: **rascunho de referência (Fase 1e)** dos nós DT (`ov8856`, `mipi_rx_ana`, `seninf`, `camsv1`, `i2c7_pins` e pinctrl) — **não aplicado ao `boot.img`**. Inclui correções da Fase 1d (`&mt6359_vcamio_ldo_reg`, `i2c7_pins` em GPIO 198/199, `drive-strength` `6`/`2`, documentação de `AVDD`/`DVDD`, `CLK_CAM_SV0` vs `CLK_CAM_SV1` e reset opcional `MT6785_TOPRGU_CAMSYS_RST`).
- `Makefile`: build Kbuild out-of-tree com `ccflags-y += -DCONFIG_VIDEOBUF2_DMA_CONTIG_MODULE=1`.

## Comportamento seguro (parâmetros do módulo)
- **`enable_hw=0`, `register_v4l2=0` (padrão):** probe 100% seguro e sem efeitos colaterais (não toca em MMIO, clocks, power domains nem registra V4L2/`v4l2-async`/`vb2`).
- **`register_v4l2=1` (com `enable_hw=0`):** registra `/dev/video*` em modo software (sem tocar em hardware); `start_streaming` recusa captura com `-ENODEV` se `enable_hw=0`.
- **`enable_hw=1`:** obtém clocks opcionais, ativa `pm_runtime` (se houver `power-domain` no DT), executa stubs de diagnóstico CSI-2/SENINF e faz dump somente leitura das janelas MMIO (`seninf` `0x1a040000`, `mipi_rx_ana` `0x11c80000`, `camsv1` `0x1a050000`).

> **Aviso:** Só use `enable_hw=1` no aparelho depois que `MT6785_POWER_DOMAIN_CAM` e os clocks de `camsys`/`topckgen` estiverem configurados no DT. Ler blocos sem clock/energia pode causar SError.

## Status Fase 1d + 1e (módulos standalone `6.16.4` e `subpmic_ldo`)

Módulos compilados standalone contra o kernel `6.16.4` (`vermagic: 6.16.4 SMP preempt mod_unload aarch64`, 0 erros e 0 warnings de compilação):

| Módulo | `.ko.zst` (com debug) | `.stripped.ko.zst` (`--strip-debug`) | Local no `chroot_native` |
| --- | ---: | ---: | --- |
| `ov8856` (`ovti,ov8856`) | 176,2 KB (`176199 B`) | 8,3 KB (`8312 B`) | `/tmp/camera-phase1d/` |
| `videobuf2-dma-contig` | 138,2 KB (`138152 B`) | 6,2 KB (`6207 B`) | `/tmp/camera-phase1d/` |
| `mt6785_seninf_camsv` (`vb2_dma_contig_memops` ativo) | 159,7 KB (`159650 B`) | 7,3 KB (`7330 B`) | `/tmp/camera-mt6785/` |

- **Status do `subpmic_ldo` / `WL2866D` (`i2c5 @0x64` ou `0x28`):** **não existe driver** para `WL2866D` ou `subpmic_ldo@64` na árvore mainline `6.16.4` (`drivers/regulator/` e `drivers/mfd/`). O kernel já possui `CONFIG_REGULATOR_FIXED_VOLTAGE=y` (built-in), permitindo usar `regulator-fixed` para bancada enquanto um driver dedicado de LDO I2C ou controle via `GPIO 123` não é validado no hardware.

## Compilação cruzada (chroot nativo pmbootstrap)
```sh
ARCH=arm64 CROSS_COMPILE=aarch64-alpine-linux-musl- \
  make -C /tmp/ksrc M=/tmp/camera-mt6785 KBUILD_MODPOST_WARN=1 modules
aarch64-alpine-linux-musl-strip --strip-debug /tmp/camera-mt6785/mt6785_seninf_camsv.ko
zstd -f -19 /tmp/camera-mt6785/mt6785_seninf_camsv.ko
```

## Próximos passos (Fase 2 — validação em hardware e captura real)
1. Validar alimentação de `ov8856` (`i2c5` `subpmic_ldo@64` / `WL2866D` vs `GPIO 123` / `regulator-fixed`), polaridade de `GPIO 94` e `CLK_CAM_SV0` vs `CLK_CAM_SV1`.
2. Aplicar o DT revisado (overlay/DTB de teste) e carregar `videobuf2-dma-contig.ko`, `ov8856.ko` e `mt6785_seninf_camsv.ko`.
3. Programar `CAMSV_TG_*` / `CAMSV_IMGO_*` + IOMMU `larb6` (`M4U_PORT_CAM_IMGO`) e tratar IRQ `GIC_SPI 279` para entregar frames RAW10 via `vb2_buffer_done()` (decodificação QR Code com `zbarimg`).
