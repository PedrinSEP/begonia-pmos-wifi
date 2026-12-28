# Status Térmico (`mediatek,mt6785-lvts`) — `xiaomi-begonia` (`6.16.4`)

> **Idioma:** **Português** (resumo técnico pronto para o próximo patch de DTB)

## O que já está pronto no kernel `6.16.4`

- Módulo upstream **`lvts_thermal.ko.zst`** já está instalado em `/lib/modules/6.16.4/kernel/drivers/thermal/mediatek/` com suporte explícito a **`mediatek,mt6785-lvts`** (`mt6785_lvts_data` em `drivers/thermal/mediatek/lvts_thermal.c`).
- 4 controladores / 8 sensores mapeados no driver:
  - `offset = 0x000`: `MT6785_BIG_CPU0` (`cal {4,5,6}`), `MT6785_BIG_CPU1` (`cal {8,9,10}`)
  - `offset = 0x100`: `MT6785_LITTLE_CPU0..2` (`cal {12..14}`, `{16..18}`, `{20..22}`)
  - `offset = 0x200`: `MT6785_GPU0..1` (`cal {24..26}`, `{28..30}`)
  - `offset = 0x300`: `MT6785_VPU` (`cal {32..34}`)
  - `def_calibration = 19000` (fallback seguro se `gt == 0`).
- Clock e reset confirmados em `ksrc`:
  - `infracfg_ao` = **`clock-controller@10001000`** (já tem `#clock-cells` e `#reset-cells` no DT vivo!).
  - Clock: **`CLK_INFRA_THERM = 9`** (`include/dt-bindings/clock/mediatek,mt6785-clk.h`).
  - Reset: **`MT6785_INFRA_THERM_CTRL_RST = 0`** (`include/dt-bindings/reset/mediatek,mt6785-resets.h`).

## Status atualizado — patch pronto!

Patch criado em **[patches/0022-mt6785-lvts-thermal.dtsi](../patches/0022-mt6785-lvts-thermal.dtsi)** com os endereços, IRQ e offsets **exatos** extraídos de `xiaomi-begonia-dev/android_kernel_xiaomi_mt6785` (`fifteen`):
- `efuse@11c10000` (3 células: `0x1b0/0x4`, `0x1c8/0x8`, `0x93c/0x1c` — encaixe byte a byte em `mt6785_lvts_data_ctrl`!)
- `thermal-sensor@1100b000`, `GIC_SPI 100 IRQ_TYPE_LEVEL_LOW`, `CLK_INFRA_THERM` (`9`), `MT6785_INFRA_THERM_CTRL_RST` (`0`).

### Próximo passo seguro
1. Fazer backup completo do `/dev/sdc34` antes de aplicar o `0022` e gravar `boot.img`.
2. Conferir polaridade do `GIC_SPI 100` (`LEVEL_LOW` vs `LEVEL_HIGH`) no primeiro probe.
3. Validar `/sys/class/thermal/thermal_zone*/temp` (~30–50 °C em idle).
