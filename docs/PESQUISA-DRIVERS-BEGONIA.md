# Pesquisa de Drivers Faltantes — Redmi Note 8 Pro (`xiaomi-begonia`, Kernel `6.16.4`)

Levantamento técnico completo feito diretamente no dispositivo (`pmos-begonia`) e cruzado com:
- Kernel ativo: `minorum/linux` @ `3a1ea7694219eb2fd513f0e630f2a882eab5c86f` (`6.16.4`)
- Kernel downstream: `xiaomi-begonia-dev/android_kernel_xiaomi_mt6785` (branch `fifteen`)

---

## 1. O que JÁ está funcionando no kernel `6.16.4`
Verificado em `/sys/devices/platform/soc/`, `/sys/bus/i2c/devices/`, `/sys/bus/spi/devices/`, `/sys/bus/iio/devices/` e `/proc/modules`:
- **Display & GPU:** `nt36672a` (CSOT), `lm36274` backlight, `panfrost` (GPU Mali-G76)
- **Touch:** `novatek-nvt-ts-spi` (`spi5` / `11019000.spi`, aparece como `spi1.0`)
- **Wi-Fi & Bluetooth:** `wlan_gen4m` + `wmt_drv` + `mtk_vendor_btif` + `bt_mtk_wmt.ko` (BlueZ `hci0`)
- **Bateria & USB-C:** `mt6359-fgadc`, `mt6359-auxadc`, `mt6360` (charger, ADC, TCPC PD, flash LEDs, indicator LED, regulators)
- **Sensores (IIO):** `bmi120` (accel+gyro em `spi2` / `11012000.spi`), `ak09918` (magnetômetro `i2c-3@0x0c`), `stk3310` (proximidade+luz `i2c-3@0x47`)
- **NFC:** `nxp-nci-i2c` (`i2c3@0x28`)
- **Outros:** `regulator-haptic`, `mt6779-keypad`, `mt6359-keys`, `rtc_mt6397`

---

## 2. Config do kernel ativo (`/proc/config.gz`) — Descoberta chave!
**Boas notícias:** os subsistemas base **JÁ ESTÃO HABILITADOS** no kernel `6.16.4`:
- `CONFIG_SOUND=y`, `CONFIG_SND=y`, `CONFIG_SND_SOC=y`, `CONFIG_SND_PCM=y`, `CONFIG_SND_JACK=y`
- `CONFIG_REGMAP=y`, `CONFIG_REGMAP_MMIO=y`, `CONFIG_REGMAP_I2C=y`, `CONFIG_REGMAP_IRQ=y`
- `CONFIG_MTK_IOMMU=y`, `CONFIG_MTK_SMI=y`, `CONFIG_MTK_CMDQ=y`, `CONFIG_MTK_SCPSYS=y`, `CONFIG_MTK_SCPSYS_PM_DOMAINS=y`
- `CONFIG_MEDIA_SUPPORT=m`, `CONFIG_VIDEO_DEV=m`, `CONFIG_MEDIA_CONTROLLER=y`, `CONFIG_VIDEO_V4L2_I2C=y`, `CONFIG_VIDEO_V4L2_SUBDEV_API=y`
- `CONFIG_MODVERSIONS` e `CONFIG_MODULE_SIG_FORCE` **desligados** (módulos out-of-tree carregam direto igual ao `bt_mtk_wmt.ko`!).

---

## 3. Áudio Interno (`AFE` + `MT6359` + `TFA9874`) — **Alto-falante ✅ / Fones P2 & Earpiece 🧪**

> **Atualização (2026-12-28):** O alto-falante (`TFA9874` + `mt6785_afe_begonia`) está **100% funcionando em silício real** (confirmado ao vivo e persistente após cold reboot). O novo driver `mt6359_begonia` para fones P2 (`HPL`/`HPR`) e earpiece (`RCV`) já foi compilado e validado nos registradores do PMIC, aguardando apenas teste físico de som. Veja os detalhes completos em [HANDOFF-COMPLETO.md](HANDOFF-COMPLETO.md).

### Mapa de hardware exato
| Bloco | Endereço / Barramento | IRQ / GPIOs | Estado |
|---|---|---|---|
| **MT6785 AFE** | `0x11210000` (size `0x1000`), SRAM `0x11211000` (`0x18000`) | `GIC_SPI 184` (`LEVEL_LOW`) | `audsys@11210000` já existe no DT; `MT6785_POWER_DOMAIN_AUDIO = 0` |
| **MT6359 Codec** (fone 3.5mm, auricular, mics) | MFD filho de `1000d000.pwrap:pmic` | `GPIO189=AUD_CLK_MOSI`, `190=AUD_SYNC_MOSI`, `191=AUD_DAT_MOSI0` | `sound/soc/codecs/mt6359.c` e `mt6359-accdet.c` já existem em `minorum/linux`! |
| **NXP TFA9874 SmartPA** (alto-falante) | `i2c6` (`0x11005000`), endereço **`0x34`** | `reset-gpio = 24`, `irq-gpio = 69`, `I2S3` (`GPIO67/68/71`) | `i2c6` está `disabled` no DT atual |

### Módulos escritos nesta sessão
1. **[audio-mt6785/mt6785_afe_begonia.c](../audio-mt6785/mt6785_afe_begonia.c)** + **[mt6785_reg.h](../audio-mt6785/mt6785_reg.h)**
   - Registra placa ALSA `Begonia MT6785 Audio` (`DL1` stereo 44.1/48 kHz, S16_LE/S32_LE).
   - Resolve os clocks diretamente pelos providers DT (`infracfg`, `topckgen`, `audsys`) e mapeia `GIC_SPI 184` via `irq_create_fwspec_mapping()`.
   - **Modo seguro por padrão (`enable_hw=0`):** carrega sem tocar MMIO até confirmar que `SCP_SYS_AUDIO` está ligado (evita SError). Com `enable_hw=1`, ativa DMA `DL1`, `AFE_I2S_CON3` (TFA9874), `AFE_ADDA_DL_SRC2_CON0` (MT6359) e `AFE_IRQ0`.
2. **[tfa9874-begonia/tfa9874_begonia.c](../tfa9874-begonia/tfa9874_begonia.c)**
   - Driver ASoC mínimo para o SmartPA `TFA9874` (`0x34`) com a sequência exata de unlock/init de `tfa_init.c` (revisões `0x0a74`/`0x0b74`/`0x0c74`).
   - Suporta binding via DT **e** parâmetro `i2c_bus=<num>` para teste direto.
3. **Workflow:** **[workflows/build-begonia-drivers.yaml](../workflows/build-begonia-drivers.yaml)** também tenta compilar `sound/soc/codecs/mt6359.c` upstream como módulo out-of-tree.
4. **DTS de referência:** **[patches/0019-arm64-dts-mediatek-mt6785-xiaomi-begonia-audio-i2c6-fp.dtsi](../patches/0019-arm64-dts-mediatek-mt6785-xiaomi-begonia-audio-i2c6-fp.dtsi)**.

---

## 4. Sensor de Digital (`goodix_5658` / `fpc_1511`) — **❌ Não funcional sem TEE**
> **Atualização (2026-12-28):** `fp_wakeup.ko` foi compilado e testado no celular real. `IRQ 31` (`mt-eint 4 Edge`, `gpio-516`) ficou em **`0` interrupções** mesmo com `pulse_reset=1`, e o regulador `vfp` (`MT6360 LDO1`) está desativado. Sensores capacitivos exigem inicialização SPI via TEE proprietário (`Trustonic`/`Beanpod`). Módulo descarregado e não persistido.
- Hardware: `spi0` (`1100a000.spi`, desativado no DT atual — `bmi120` está em `spi2`), **`irq-gpio = 4`** (`IRQ_TYPE_EDGE_RISING`), **`reset-gpio = 3`**.
- **Limitação real:** leitura/comparação biométrica exige o TEE proprietário (`Trustonic`/`Beanpod`), indisponível no mainline.
- **Solução criada:** **[fp-wakeup/fp_wakeup.c](../fp-wakeup/fp_wakeup.c)** — usa a nova API GPIO de 6.16 (`gpio_device_find_by_fwnode` + `gpiochip_request_own_desc`) para não depender de base numérica dinâmica e envia `KEY_WAKEUP` (com debounce configurável e `enable_irq_wake`) ao tocar no sensor traseiro. **Não precisa reflashear o kernel!**

---

## 5. IR Blaster (`irtx_pwm`) — **✅ FUNCIONANDO (`/dev/lirc0`)**
> **Atualização (2026-12-28):** Confirmado diretamente no DTBO stock (`/dev/sdc36`): **`GPIO 26`, `FUNC 1` (`PWM_0`) = `pwm0@11006000` canal 0**. Patch aplicado em [patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi](../patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi). `pwm_mediatek`, `pwm_ir_tx` e `rc_core` auto-carregam no boot e `/dev/lirc0` (`root:plugdev 0660`) transmitiu burst `38 kHz / 33% duty` com sucesso!
- Hardware downstream: `irtx@1100d000` + `irtx_pwm` (`pwm_ch = 0`, `pwm_data_invert = 0`).
- Usa PWM (`drivers/misc/mediatek/irtx/mtk_irtx_pwm.c`, portadora padrão ~38 kHz).
- No kernel `6.16.4`, ainda falta verificar se `mt6785` tem driver PWM/pinctrl habilitado antes de escrever o driver `lirc`/`pwm-ir-tx`.

---

## 6. Câmera (`camsys` + `imgsys` + `seninf` + sensores) — Muito complexo (longo prazo)
- Sensores listados em `begonia_user_defconfig`:
  - Traseira principal (64 MP): `s5kgw1` (`sunny` / `ofilm`)
  - Ultrawide: `ov8856` (`sunny` / `ofilm`)
  - Frontal: `s5k3t2` / `s5k3t1`
  - Macro / Profundidade: `gc2375` / `ov02a10` / `gc5035`
- Clocks e LARBs já existem no DT (`camsys@1a000000`/`larb6`, `imgsys@15020000`/`larb5`).
- **Por que não dá para fazer como um `.ko` simples:** não existe driver V4L2/ISP `seninf`+`camsys` mainline para MT6785 (nem pipeline handler `libcamera`), e `CONFIG_VIDEO_DEV` está como módulo (`=m`), exigindo port completo do subsistema ISP/CSI-2 + power sequence dos sensores + kernel rebuild.

---

## 7. Modem / Celular (`CCCI`) — Fora do escopo de módulo out-of-tree
- Depende da interface proprietária MediaTek `CCCI` (IPC com o firmware do baseband). Sem suporte mainline.

---

## 8. Como compilar no GitHub Actions (quando o token estiver disponível)
1. Copiar para o repositório `PedrinSEP/begonia-pmos-wifi`:
   - `fp-wakeup/`
   - `tfa9874-begonia/`
   - `audio-mt6785/`
   - `workflows/build-begonia-drivers.yaml` → `.github/workflows/build-begonia-drivers.yaml`
2. Dar `push` para `main` e disparar o workflow **`build-begonia-drivers.yaml`** (runner `ubuntu-24.04-arm`, ~2 min).
3. Baixar o artifact `begonia-extra-drivers-6.16.4`, copiar os `.ko.zst` para `/usr/lib/modules/6.16.4/extra/` no host `pmos-begonia`, rodar `sudo depmod -a` e testar:
   ```bash
   # Digital -> acordar tela (teste seguro imediato)
   sudo modprobe fp_wakeup
   # Áudio AFE em modo seguro (verifica clocks e IRQ sem tocar MMIO)
   sudo modprobe mt6785_afe_begonia
   dmesg | tail -n 30
   ```
   > Só passe `enable_hw=1` em `mt6785_afe_begonia` depois de garantir que o power domain `MT6785_POWER_DOMAIN_AUDIO` está ativo (via DT patch `0019` em um próximo build de `boot.img`).

---

## 9. Autostart do Antigravity CLI (`begonia-pmos`)
> **Atualização (2026-12-28):** `agy remote-control start` **deleta** qualquer unit chamada `agy-remote-control.service`. A solução definitiva usa **`~/.config/systemd/user/begonia-agy-rc.service`** (`Type=simple`, `KillMode=process`, `Restart=always`, `RestartSec=10`) + `sudo loginctl enable-linger user` + `~/.local/bin/agy-rc-supervisor.sh` (com espera por DNS e `GODEBUG=netdns=cgo`).
