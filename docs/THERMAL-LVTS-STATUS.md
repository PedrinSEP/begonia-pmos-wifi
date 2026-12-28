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

## O que falta para ativar em hardware real (próximo patch DTB `0022`)

1. **`/sys/bus/nvmem/devices/` está vazio** — o binding `mediatek,lvts-thermal.yaml` exige **`nvmem-cells` (mín. 3 células, 36+ bytes)** lidas em `lvts_calibration_read()`.
2. Confirmar no DT/kernel downstream (`xiaomi-begonia-dev/android_kernel_xiaomi_mt6785`, `mt6785.dts`):
   - Endereço físico e tamanho do bloco **`efuse` / `devinfo`** (tipicamente `0x11c10000` / `0x11f10000`) e offsets exatos dos 3 registros de calibração LVTS.
   - Endereço físico e **SPI IRQ** exatos do bloco **`lvts`** no MT6785.
3. Fazer backup completo do `/dev/sdc34` (boot atual) antes de aplicar o patch `0022` com `efuse` + `lvts` + `thermal-zones` (trips `passive`/`critical`).
4. Validar leitura em `/sys/class/thermal/thermal_zone*/temp` (milli-°C plausíveis, ~30–50 °C em idle).
