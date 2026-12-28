# `camera-mt6785` — Esqueleto Safe-Probe (Fase 1)

Driver out-of-tree **safe-probe** da Fase 1 de bring-up da câmera no **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785, kernel mainline `6.16.4`)**.

Referência principal: [`../docs/CAMERA-BRINGUP-PHASE1.md`](../docs/CAMERA-BRINGUP-PHASE1.md).

## Conteúdo
- `mt6785_seninf_camsv.c`: stub `platform_driver` (`GPL-2.0-only`) para:
  - `mediatek,mt6785-seninf`
  - `mediatek,mt6785-camsv`
- `Makefile`: build Kbuild out-of-tree no padrão de `audio-mt6785-mic/Makefile`.

## Comportamento seguro (`enable_hw`)
- **`enable_hw=0` (padrão):** carregar/probing do módulo **não** toca em MMIO, clocks nem power domains.
- **`enable_hw=1`:** mapeia via `devm_ioremap` e faz dump apenas leitura dos registradores iniciais de versão/status:
  - `seninf`: `0x1a040000` (`0xa000`)
  - `mipi_rx_ana`: `0x11c80000` (`0xc000`)
  - `camsv1`: `0x1a050000` (`0x1000`)

> **Aviso:** Só use `enable_hw=1` no aparelho depois que `MT6785_POWER_DOMAIN_CAM` e os clocks de `camsys`/`topckgen` estiverem ligados (via DT ou código). Ler blocos sem clock/energia pode causar SError.

## Compilação cruzada (chroot nativo pmbootstrap)
```sh
ARCH=arm64 CROSS_COMPILE=aarch64-alpine-linux-musl- \
  make -C /tmp/ksrc M=/tmp/camera-mt6785 KBUILD_MODPOST_WARN=1 modules
zstd -f -19 /tmp/camera-mt6785/mt6785_seninf_camsv.ko
```

## Próximos passos (Fase 1b)
Conforme `docs/CAMERA-BRINGUP-PHASE1.md`:
1. **Marco 1A (I2C + power-on):** habilitar `i2c5` (`subpmic_ldo@64`) e `i2c7` no DT, confirmar probe do `ov8856 @ 0x10` (chip ID `0x00885a` no `0x300a`) e validar `gpio94` (`cam_mipi_switch_sel`).
2. **Power/Clocks:** ligar `MT6785_POWER_DOMAIN_CAM` via `pm_runtime` e clocks `cam_seninf`, `top_seninf0..2`, `cam_main`, `cam_tg` e `camsv` (`CLK_CAM_SV0`).
3. **SENINF + MIPI RX ANA:** registrar `v4l2_subdev`, programar `mipi_rx_ana_csi*` (termo/lane swap/settle time para 2 ou 4 lanes D-PHY do `ov8856`) e rotear `SENINF_MUX` → `CAMSV1`.
4. **CAMSV1 + V4L2:** registrar `media_device`, `v4l2_device`, `v4l2_async_notifier`, `/dev/video0` (`vb2_dma_contig` + IOMMU `M4U_PORT_CAM_IMGO`), configurar `CAMSV_TG_*`/`CAMSV_IMGO_*` e IRQ `GIC_SPI 279` para captura RAW10 (`zbarimg`).
