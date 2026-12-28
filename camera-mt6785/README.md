# `camera-mt6785` — Driver Fase 1c (SENINF + MIPI RX + CAMSV1)

Driver out-of-tree **safe-probe** da **Fase 1c** de bring-up da câmera no **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785, kernel mainline `6.16.4`)**.

Referência principal: [`../docs/CAMERA-BRINGUP-PHASE1.md`](../docs/CAMERA-BRINGUP-PHASE1.md).

## Conteúdo
- `mt6785_seninf_camsv.c`: `platform_driver` (`GPL-2.0-only`) para `mediatek,mt6785-seninf` e `mediatek,mt6785-camsv`, com:
  - Hooks opcionais de `pm_runtime` (`DEFINE_RUNTIME_DEV_PM_OPS`) e lookup opcional de clocks via `devm_clk_get_optional` (`cam_seninf`, `top_seninf0..2`, `cam_main`, `cam_tg`, `camsv`, `cam_larb6`, `cam_gals`).
  - Esqueleto V4L2 (`v4l2_device` + `/dev/video*` com `querycap`/`enum_fmt`/`g_fmt`/`try_fmt`/`s_fmt` para `SBGGR10`/`SGRBG10`), isolado atrás de `register_v4l2=1`.
  - **Fase 1c — `v4l2_async_notifier`:** scaffold (`v4l2_async_nf_add_fwnode_remote`) protegido por `IS_ENABLED(CONFIG_V4L2_ASYNC)` e ativado apenas quando `register_v4l2=1` (e há endpoint DT ou `enable_hw=1`) para fazer binding do sensor `ov8856 @ i2c7 0x10`.
  - **Fase 1c — `vb2_queue` / `vb2_dma_contig`:** scaffold completo de captura DMA (`queue_setup`, `buf_prepare`, `buf_queue`, `start_streaming`/`stop_streaming`, `vb2_ioctl_*`, `vb2_fop_*`) protegido por `#if IS_ENABLED(CONFIG_VIDEOBUF2_DMA_CONTIG)`, compilando sem erros ou warnings mesmo quando `CONFIG_VIDEOBUF2_DMA_CONTIG` ainda não está habilitado no kernel.
  - Zero escritas MMIO inseguras (nem quando `enable_hw=0`, nem no scaffold atual com `enable_hw=1`).
- `mt6785-camera-draft.dtsi`: **rascunho de referência** dos nós DT (`ov8856`, `mipi_rx_ana`, `seninf`, `camsv1` e pinctrl) — **não aplicado ao `boot.img`**.
- `Makefile`: build Kbuild out-of-tree.

## Comportamento seguro (parâmetros do módulo)
- **`enable_hw=0`, `register_v4l2=0` (padrão):** probe 100% seguro e sem efeitos colaterais (não toca em MMIO, clocks, power domains nem registra V4L2/`v4l2-async`/`vb2`).
- **`register_v4l2=1` (com `enable_hw=0`):** registra `/dev/video*` em modo software (sem tocar em hardware); `start_streaming` recusa captura com `-ENODEV` se `enable_hw=0`.
- **`enable_hw=1`:** obtém clocks opcionais, ativa `pm_runtime` (se houver `power-domain` no DT), executa stubs de diagnóstico CSI-2/SENINF e faz dump somente leitura das janelas MMIO (`seninf` `0x1a040000`, `mipi_rx_ana` `0x11c80000`, `camsv1` `0x1a050000`).

> **Aviso:** Só use `enable_hw=1` no aparelho depois que `MT6785_POWER_DOMAIN_CAM` e os clocks de `camsys`/`topckgen` estiverem configurados no DT. Ler blocos sem clock/energia pode causar SError.

## Status do `.config` atual do kernel `6.16.4` e flags necessárias para captura DMA real

No `.config` atual do kernel `6.16.4` em `chroot_native` (`/tmp/ksrc/.config`):
- **Já habilitados:**
  - `CONFIG_MEDIA_SUPPORT=m`, `CONFIG_MEDIA_CAMERA_SUPPORT=y`, `CONFIG_MEDIA_CONTROLLER=y`
  - `CONFIG_VIDEO_DEV=m`, `CONFIG_VIDEO_CAMERA_SENSOR=y`
  - `CONFIG_V4L2_ASYNC=m`, `CONFIG_V4L2_FWNODE=m`
  - `CONFIG_VIDEOBUF2_CORE=m`, `CONFIG_VIDEOBUF2_V4L2=m`, `CONFIG_VIDEOBUF2_MEMOPS=m`, `CONFIG_VIDEOBUF2_VMALLOC=m`
  - `CONFIG_DMA_CMA=y`
- **Pendentes para captura DMA real (Fase 1d):**
  - `CONFIG_VIDEOBUF2_DMA_CONTIG=m` (atualmente **não definido**; necessário para `vb2_dma_contig_memops` e buffers DMA contíguos do CAMSV1/IOMMU `larb6`)
  - `CONFIG_VIDEO_OV8856=m` (atualmente `# CONFIG_VIDEO_OV8856 is not set`; driver do sensor alvo `ovti,ov8856 @ i2c7 0x10`)

## Compilação cruzada (chroot nativo pmbootstrap)
```sh
ARCH=arm64 CROSS_COMPILE=aarch64-alpine-linux-musl- \
  make -C /tmp/ksrc M=/tmp/camera-mt6785 KBUILD_MODPOST_WARN=1 modules
zstd -f -19 /tmp/camera-mt6785/mt6785_seninf_camsv.ko
```

## Próximo passo (Fase 1d — captura real em hardware)
1. Recompilar o kernel `6.16.4` com `CONFIG_VIDEOBUF2_DMA_CONTIG=m` e `CONFIG_VIDEO_OV8856=m`.
2. Validar `subpmic_ldo@64` (`i2c5`) / `GPIO 123` / `GPIO 94` e aplicar o DT revisado.
3. Programar `CAMSV_TG_*` / `CAMSV_IMGO_*` + IOMMU `larb6` (`M4U_PORT_CAM_IMGO`) e tratar IRQ `GIC_SPI 279` para entregar frames RAW10 via `vb2_buffer_done()` (decodificação QR Code com `zbarimg`).
