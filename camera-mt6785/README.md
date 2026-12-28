# `camera-mt6785` — Driver Fase 1b (SENINF + MIPI RX + CAMSV1)

Driver out-of-tree **safe-probe** da **Fase 1b** de bring-up da câmera no **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785, kernel mainline `6.16.4`)**.

Referência principal: [`../docs/CAMERA-BRINGUP-PHASE1.md`](../docs/CAMERA-BRINGUP-PHASE1.md).

## Conteúdo
- `mt6785_seninf_camsv.c`: `platform_driver` (`GPL-2.0-only`) para `mediatek,mt6785-seninf` e `mediatek,mt6785-camsv`, agora com:
  - Hooks opcionais de `pm_runtime` (`DEFINE_RUNTIME_DEV_PM_OPS`), ativados somente quando há `power-domains` anexado no DT (fallback seguro caso ausente).
  - Lookup opcional de clocks via `devm_clk_get_optional` (`cam_seninf`, `top_seninf0..2`, `cam_main`, `cam_tg`, `camsv`, `cam_larb6`, `cam_gals`).
  - Esqueleto V4L2 mínimo (`v4l2_device` + `/dev/video*` com `querycap`/`enum_fmt`/`g_fmt`/`try_fmt`/`s_fmt` para `SBGGR10`/`SGRBG10`), isolado atrás de `register_v4l2=1`.
  - Stubs diagnósticos (somente leitura/log) para configuração CSI-2 D-PHY (`mipi_rx_ana`), mux `SENINF -> CAMSV1` e parâmetros do sensor alvo `ov8856` (`i2c7 @0x10`, `MCLK=GPIO 121`, `RESET=GPIO 125 ACTIVE_LOW`, `MIPI_SWITCH=GPIO 94`, `link-frequencies` `720`/`360 MHz`).
- `mt6785-camera-draft.dtsi`: **rascunho de referência** dos nós DT (`ov8856`, `mipi_rx_ana`, `seninf`, `camsv1` e pinctrl) — **não aplicado ao `boot.img`**.
- `Makefile`: build Kbuild out-of-tree.

## Comportamento seguro (parâmetros do módulo)
- **`enable_hw=0`, `register_v4l2=0` (padrão):** probe 100% seguro e sem efeitos colaterais (não toca em MMIO, clocks, power domains nem registra `/dev/video*`).
- **`register_v4l2=1` (com `enable_hw=0`):** registra apenas o esqueleto `v4l2_device` + `/dev/video*` em modo software, sem acessar hardware.
- **`enable_hw=1`:** obtém clocks opcionais, ativa `pm_runtime` (se houver `power-domain` no DT), executa stubs de diagnóstico CSI-2/SENINF e faz dump somente leitura das janelas MMIO (`seninf` `0x1a040000`, `mipi_rx_ana` `0x11c80000`, `camsv1` `0x1a050000`).

> **Aviso:** Só use `enable_hw=1` no aparelho depois que `MT6785_POWER_DOMAIN_CAM` e os clocks de `camsys`/`topckgen` estiverem configurados no DT. Ler blocos sem clock/energia pode causar SError.

## Compilação cruzada (chroot nativo pmbootstrap)
```sh
ARCH=arm64 CROSS_COMPILE=aarch64-alpine-linux-musl- \
  make -C /tmp/ksrc M=/tmp/camera-mt6785 KBUILD_MODPOST_WARN=1 modules
zstd -f -19 /tmp/camera-mt6785/mt6785_seninf_camsv.ko
```

## Próximo passo (Fase 1c)
1. **Captura DMA (`vb2_dma_contig`):** habilitar `CONFIG_VIDEOBUF2_DMA_CONTIG`, integrar fila `vb2_queue` + IOMMU `larb6` (`M4U_PORT_CAM_IMGO`), programar `CAMSV_TG_*` / `CAMSV_IMGO_*` e tratar IRQ `GIC_SPI 279`.
2. **Binding do sensor (`v4l2-async`):** registrar `media_device` + `v4l2_async_notifier` para ligar `ov8856` (`i2c7 @0x10`, chip ID `0x00885a @0x300a`) ao `seninf` e `camsv1`.
3. **Validação em hardware:** confirmar `subpmic_ldo@64` (`i2c5`) / `GPIO 123` / `GPIO 94`, aplicar o DT revisado e capturar frame RAW10 para decodificação de QR Code (`zbarimg`).
