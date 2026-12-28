# Nura Phase A — Deep Sleep, Power & USB Suspend (`xiaomi-begonia`, Kernel `6.16.4`)

Pacote de preparação **Phase A** para portar **Deep Sleep (SPM Suspend)**, **CPUIdle (`cpu-off`)**, **Power-off/Reboot-mode via PMIC MT6359**, **Watchdog**, **USB Suspend/Resume (MTU3 + xHCI)** e **LVTS Resume** para o `xiaomi-begonia` (Helio G90T / MT6785) no kernel `6.16.4`.

---

## Créditos e Atribuição

Todo o mérito técnico e autoria original dos 20 patches em `patches/` pertence a **Kreata Media** no projeto **[darkonline/nura-xiaomi-begonia](https://github.com/darkonline/nura-xiaomi-begonia)**.

- Todos os arquivos em `patches/` são cópias fiéis dos originais, preservando integralmente os cabeçalhos (`From:`, `Date:`, `Subject:`) e as mensagens de commit de **Kreata Media**.
- O snippet `mt6785-cpuidle-cpu-off.dtsi` é uma adaptação standalone do patch `0023` da mesma autora.

## Separação de Licença (`GPL-2.0-only`)

Conforme definido no repositório upstream `darkonline/nura-xiaomi-begonia`:
- **Kernel patches (`patches/*.patch`), `mt6785-cpuidle-cpu-off.dtsi`, `kconfig.fragment` e `series`**: licenciados sob **`GPL-2.0-only`** (código derivado/aplicado ao kernel Linux).
- **Separação estrita**: este diretório contém **apenas** código de kernel/DTS sob `GPL-2.0-only`. Nenhum componente MIT de userspace do Nura nem firmwares proprietários (MIUI/MediaTek/Xiaomi/NXP) estão incluídos aqui.

---

## Ordem Exata de Aplicação (`series`)

Aplicar rigorosamente na ordem listada em [`series`](./series):

| Ordem | Patch | Subsistema / Função |
|------:|-------|---------------------|
| 1 | `0022-rtc-mt6397-Add-MT6359-power-off-via-PWRHOLD.patch` | RTC MT6359: power-off real limpando `RG_PWRHOLD` |
| 2 | `0023-arm64-dts-mediatek-mt6785-Add-CPU-idle-state.patch` | DTS `mt6785.dtsi`: PSCI `cpu-off` em `cpu0..cpu7` *(opcional se usar o `.dtsi` standalone)* |
| 3 | `0024-rtc-mt6397-Set-MediaTek-LK-reboot-mode-flags-on-MT63.patch` | RTC MT6359: flags `RTC_PDN1` para `reboot bootloader` / `recovery` |
| 4 | `0034-watchdog-mtk_wdt-Ping-within-the-bark-window-and-sto.patch` | Watchdog: ping na janela de bark e parada limpa no suspend |
| 5 | `0055-arm64-dts-mediatek-mt6785-Add-the-subsys-clocks-of-t.patch` | DTS `mt6785.dtsi`: subsys clocks nos domínios MM, ISP e VENC |
| 6 | `0056-clk-mediatek-mt6785-infra-Keep-the-DVFSRC-gate-on.patch` | Clock infra: mantém gate DVFSRC ligado |
| 7 | `0057-soc-mediatek-Add-MT6785-system-suspend-through-the-S.patch` | SoC: driver `mt6785-spm-suspend` (SPM + SSPM + SiP CPU hotplug) |
| 8 | `0058-pmdomain-mediatek-mt6785-Keep-CONN-and-MD-on-for-wak.patch` | PM Domain: mantém CONN e MD para wakeup |
| 9 | `0060-usb-mtu3-Stop-the-device-controller-without-a-cable.patch` | USB MTU3: para device controller sem cabo conectado |
| 10 | `0061-usb-mtu3-Set-the-device-IP-up-again-after-a-system-s.patch` | USB MTU3: reinicializa device IP pós-suspend |
| 11 | `0062-usb-mtu3-Report-the-disconnect-when-the-cable-goes.patch` | USB MTU3: reporta desconexão ao remover cabo |
| 12 | `0065-usb-mtu3-Stop-the-device-controller-for-a-system-sus.patch` | USB MTU3: para device controller ao entrar em suspend |
| 13 | `0066-arm64-dts-mediatek-begonia-Cap-the-GPU-at-806-MHz.patch` | DTS `begonia`: limita GPU OPP a 806 MHz (MT6785T / Helio G90T) |
| 14 | `0068-leds-core-make-the-brightness-workqueue-freezable.patch` | LEDs: torna brightness workqueue freezable no suspend |
| 15 | `0069-power-supply-mt6360-turn-the-BC1.2-detector-off-when.patch` | MT6360 Charger: desliga detector BC1.2 ao suspender |
| 16 | `0103-usb-mtu3-Set-the-IP-up-again-whenever-it-lost-power.patch` | USB MTU3: reinicializa IP após perda de energia no suspend |
| 17 | `0104-usb-xhci-mtk-Reinitialise-the-xHC-after-a-power-loss.patch` | USB xHCI-MTK: reinicializa host controller após power-loss |
| 18 | `0105-usb-mtu3-Let-the-host-devices-go-before-giving-the-p.patch` | USB MTU3: libera dispositivos host antes de ceder a porta |
| 19 | `0133-soc-mediatek-mt6785-spm-suspend-log-the-PCM-watchdog.patch` | SPM Suspend: log de diagnóstico do PCM watchdog |
| 20 | `0136-thermal-drivers-mediatek-lvts-re-initialize-the-controllers-on-resume.patch` | LVTS Thermal: reinicializa controladores e thresholds no resume |

### Mesclando o Kconfig

```bash
./scripts/kconfig/merge_config.sh -m .config /caminho/para/nura-port/phase-a-deepsleep/kconfig.fragment
make olddefconfig
```

---

## Notas de Conflito e Rebase

- **Zero conflito com nossos patches locais**:
  - `patches/0019-mt6785-xiaomi-begonia-audio-i2c6.dtsi` — sem sobreposição (`&{/} afe_begonia`, `&i2c6`, `&mt6359_vaud18_ldo_reg`, `&pio`).
  - `patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi` — sem sobreposição (`&{/} ir-tx`, `&pio`, `&pwm0`).
  - `patches/0022-mt6785-lvts-thermal.dtsi` — sem sobreposição (`&soc { efuse; lvts; }` e `/ { thermal-zones; }`).
  - `patches/0021-power-supply-mt6359-fgadc-invert-current-polarity.patch` — sem sobreposição.
- **Uso do `mt6785-cpuidle-cpu-off.dtsi`**:
  - Se incluir `mt6785-cpuidle-cpu-off.dtsi` via `#include` no `mt6785-xiaomi-begonia.dts`, **pule o patch `0023`** na aplicação da série para evitar nó `idle-states` duplicado.
- **Contexto de `0022` e `0024` (`drivers/rtc/rtc-mt6397.c`)**:
  - Os patches `0022` e `0024` foram gerados na árvore Nura após o `0016-rtc-mt6397-Implement-nvmem.patch`. Em uma árvore `6.16.4` sem o `0016`, eles podem exigir `git am -3` ou um ajuste mínimo de 2 linhas de contexto adjacente em `mtk_rtc_probe` / `mtk_rtc_irq_handler_thread` (sem dependência funcional de `nvmem`).
- **Contexto de `0066` (`mt6785-xiaomi-begonia.dts`)**:
  - Apenas adiciona `&gpu_opp_table { /delete-node/ opp-821000000..900000000; };` acima de `&gpu`; sem conflito com nossos `#include` de DTSI.

---

## Checklist de Testes Pós-Resume (Live)

Executar após compilar/testar em dispositivo real (`rtcwake -m mem -s 15` ou botão Power):

- [ ] **Deep Sleep / SPM**:
  - `rtcwake -m mem -s 15` entra em `mem` e acorda em ~15s sem travar nem reiniciar.
  - `dmesg` sem timeouts de power-domain (`MM`/`ISP`/`VENC`) e sem disparo do PCM watchdog (`0133`).
  - `cat /sys/devices/system/cpu/cpu0/cpuidle/state1/usage` incrementa (`cpu-off` ativo).
  - `poweroff` desliga o PMIC completamente (`PWRHOLD`, `0022`) e `reboot bootloader` entra em fastboot (`0024`).
- [ ] **Wi-Fi**:
  - Interface `wlan0` permanece funcional pós-resume, reconecta ao AP e responde `ping`.
- [ ] **Bluetooth**:
  - `bt_bridge` / `hci0` permanece UP pós-resume; scan/conexão com dispositivo BT funciona.
- [ ] **LVTS Thermal (`0136`)**:
  - Todos os `/sys/class/thermal/thermal_zone*/temp` retornam temperaturas válidas em miligraus pós-resume (nenhum `-ENODATA`).
- [ ] **Áudio 4/4**:
  - Alto-falante (TFA9874), Earpiece, Fone P2 (headset jack) e Microfones gravando/reproduzindo normalmente pós-resume.
- [ ] **USB NCM / MTP (+ OTG)**:
  - Desconectar/reconectar cabo USB antes e depois do suspend: gadget **NCM** (SSH via USB) e **MTP** sobem limpos; modo host/OTG (xHCI) detecta dispositivos pós-resume.
- [ ] **Cheip OS**:
  - Shell/UI volta responsiva após acordar, controle de brilho/LEDs funciona sem travar o freezer (`0068`), GPU respeita teto de 806 MHz (`0066`).
- [ ] **Waydroid**:
  - Container Waydroid sobrevive ao ciclo suspend/resume com display e rede/bridge operacionais.
