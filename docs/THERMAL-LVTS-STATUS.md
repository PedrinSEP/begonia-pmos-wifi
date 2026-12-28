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

## Status atualizado — **100% VERIFICADO EM HARDWARE REAL!**

Patch aplicado no `/dev/sdc34` (backup em `boot-backup-pre-thermal-dtb.img`), usando **[patches/0022-mt6785-lvts-thermal.dtsi](../patches/0022-mt6785-lvts-thermal.dtsi)** com endereços, IRQ e offsets **exatos** de `xiaomi-begonia-dev/android_kernel_xiaomi_mt6785` (`fifteen`):
- **`efuse@11c10000` (`nvmem_mtk_efuse` → `nvmem0`):** leitura real confirmada de fábrica:
  - `0x1b0` (`golden_temp`): **`0xa880003c`** (`60 °C`)
  - `0x1c8` (`big0`): **`0x00004bcc`** (`19404`)
  - `0x1cc` (`big1`): **`0x15004bcb`** (`19403`)
  - `0x93c` (`lit0`): **`0xab004bb1`** (`19377`)
  - `0x948` (`gpu0`): **`0xad004bc2`** (`19394`)
- **`thermal-sensor@1100b000` (`lvts_thermal`, `GIC_SPI 100 IRQ_TYPE_LEVEL_LOW`, `CLK_INFRA_THERM=9`, `MT6785_INFRA_THERM_CTRL_RST=0`):**
  - `thermal_zone0` (`cpu-big0-thermal`): **`71.8 °C`** (boot) → **`58.5 °C`** (idle!)
  - `thermal_zone1` (`cpu-little0-thermal`): **`68.2 °C`** (boot) → **`59.0 °C`** (idle!)
  - `thermal_zone2` (`gpu0-thermal`): **`57.6 °C`** (boot) → **`55.1 °C`** (idle!)
- **`0` unidades falhando** (sistema e usuário); Wi-Fi, BT, IR, `begonia-mic-init` e `begonia-jackd` seguem 100% intactos!
