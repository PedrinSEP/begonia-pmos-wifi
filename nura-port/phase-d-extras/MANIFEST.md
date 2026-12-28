# Nura Phase D — Manifesto e Guia de Staging (Licenças Separadas)

Referência upstream local analisada:
- Repositório: `~/nura-xiaomi-begonia-study/` (`https://github.com/darkonline/nura-xiaomi-begonia`)
- Commit HEAD verificado: `04ce6ff`
- Kernel alvo: `6.16.4` (`linux-postmarketos-mediatek-mt6785`)
- Tarball `extmod` (referência externa — **NÃO commitar no git**):
  - Arquivo: `sources/extmod/begonia-extmod-20261228.tar.xz` (3,9 MB)
  - SHA-512: `7c692cb73395160334426745b143a85089b23dbdb9be3ab1b64c0cfecc3019d88eb84c0e2e51e789069a116097db274735efb4a5305a43d80171d03f6ac8d1e5`
  - Revisões internas (`VERSIONS`): `begonia-wifi 360bdf8`, `ccci deb04d0`, `tfa98xx 0b7f4e6`, `vcodec de0baac`, `vpu f6f232e`, `mtk-dev-modules 85bb70a`, `extmod efd65a0`

> **Política Zero-Blobs:** Nenhum tarball grande, firmware proprietário, imagem de partição (`system.bin`/`vendor.bin`), chroot `mnld`/`vpud` ou arquivo NVRAM deve ser copiado para este repositório git. Em produção/APKBUILD, baixe o source upstream pela tag do GitHub (`archive/refs/tags/<tag>.tar.gz`) e valide o SHA-512.

---

## 1. Modem 4G LTE + SMS + Dados

- **Licenças:**
  - Kernel patches + `extmod/ccci`: **GPL-2.0-only**
  - `sources/begonia-modem/`: **MIT** (Kreata Media)
  - `sources/packages/modemmanager/`: **GPL-2.0-or-later AND LGPL-2.1-or-later** (plugin `mtk-ccci` por Jan Benedikt / `karagos01/plinius-mainline`, adaptado por Kreata Media)
- **Kernel patches (`series-modem.txt`, em `sources/kernel/`):**
  - `0048-arm64-dts-mediatek-mt6785-xiaomi-begonia-Describe-th.patch` (DTS: modem/CCCI/cldma/md)
  - `0049-soc-mediatek-pwrap-MT6785-Turn-the-CRC-check-off-aft.patch` (`drivers/soc/mediatek/mtk-pmic-wrap.c`)
  - `0050-arm64-dts-mediatek-mt6785-xiaomi-begonia-Keep-the-mo.patch` (DTS: reserved-memory/regulators do modem)
  - `0051-arm64-dts-mediatek-mt6785-xiaomi-begonia-Add-DPMAIF-.patch` (DTS: DPMAIF para tráfego de dados LTE)
- **Out-of-tree module (`begonia-extmod-20261228.tar.xz`):**
  - Diretório interno: `begonia-extmod-20261228/ccci/` (`ccci_util`, `ccmni`, `compat`, `eccci`, `Kbuild`)
  - Alvo Make: `make KDIR=<kbuild> ccci` (requer `CONFIG_WWAN=m`)
- **Userspace (`sources/begonia-modem/`):**
  - Binários C estáticos (`aarch64-linux-gnu-gcc -static -O2`): `md_fsd.c`, `md_rpcd.c`, `ccci_mdinit.c`, `at_chat.c` (utilitários opcionais: `call_dial.c`, `call_watch.c`, `md_stop.c`, `mux_test.c`, `fs_sniff.c`)
  - Serviços (`dist/`): `begonia-modem.sh`, `begonia-modem.service`, `begonia-modem-load.service`, `begonia-modem-fsd.service`, `begonia-modem-rpcd.service`, `ModemManager.service.d/50-begonia-modem.conf`, `install.sh`
- **Pacote (`sources/packages/modemmanager/`):**
  - `APKBUILD` (base Alpine 3.25, `pkgver=1.25.95_git20261117`, `pkgrel=50`)
  - Plugin embutido `mtk-ccci`: `mm-plugin-mtk-ccci.c`, `mm-broadband-modem-mtk-ccci.{c,h}`, `mm-broadband-bearer-mtk-ccci.{c,h}`, `mm-mtk-ccci-mipc.{c,h}`, `modemmanager.rules`, `modemmanager.initd`
- **Blobs / dados locais (NÃO commitar):** firmware de modem e partições NVRAM (`md1img`, `nvdata`, `nvram`) lidos diretamente do dispositivo em runtime.

---

## 2. GPS / GNSS

- **Licenças:**
  - Kernel patches + `extmod/wifi/gps`: **GPL-2.0-only**
  - `sources/begonia-gps/`: **MIT** (Kreata Media)
  - Chroot `mnld` gerado localmente: **Proprietário** (extraído do aparelho do usuário — **NÃO commitar**)
- **Kernel patches (`series-gps.txt`, em `sources/kernel/`):**
  - `0070-arm64-dts-mediatek-begonia-GPS-LNA-pin-states.patch` (DTS: estados de pinos do LNA de GPS)
  - `0072-arm64-dts-mediatek-begonia-drop-slew-rate-from-the-G.patch` (DTS: remove slew-rate dos pinos GPS LNA)
- **Out-of-tree module (`begonia-extmod-20261228.tar.xz`):**
  - Diretório interno: `begonia-extmod-20261228/wifi/gps/` -> produz `gps_drv.ko` (`/dev/stpgps`)
  - Alvo Make: `make KDIR=<kbuild> gps` (depende de `btif`, `connadp`, `wmt` já construídos na Fase A/B)
- **Userspace (`sources/begonia-gps/`):**
  - `begonia-gnssd.py` (ponte NMEA para GeoClue), `propshim/propshim.c` (shim de propriedades Android 32-bit para `mnld` e `vpud`), `props.txt`, `gps-run.sh`, `gnss-watch.py`, `halprobe.py`, `logdw.py`
  - Serviços (`dist/`): `begonia-mnld.service`, `begonia-mnld.sh`, `begonia-gnss.service`, `90-begonia-gnss.conf`
  - Script gerador local: `make-root.sh` (extrai `linker`, `mnld`, `MNL_Config.xml`, `/etc/gnss`, `fstab.mt6785` de `~/begonia-backup/user/{system,vendor}.bin`)
- **Blobs / dados privados (NÃO commitar):** saída de `make-root.sh` e arquivos NVRAM de GPS em `/var/lib/begonia-gps/nvdata`.

---

## 3. Fast Charging 18W (`SMB1351`) + Fuel Gauge + LBAT Throttle

- **Licenças:**
  - Todos os patches de kernel: **GPL-2.0-only**
- **Kernel patches (`series-fastcharge.txt`, em `sources/kernel/`):**
  - `0106-arm64-dts-mediatek-mt6785-xiaomi-begonia-Enable-I2C8.patch` (DTS: habilita I2C8 para SMB1351)
  - `0107-power-supply-Add-SMB1351-parallel-charger-driver-for.patch` (Driver `smb1351_charger.c`, adiciona `CONFIG_CHARGER_SMB1351`)
  - `0108-arm64-dts-mediatek-mt6785-xiaomi-begonia-Add-the-SMB.patch` (DTS: nó SMB1351 no I2C8)
  - `0109-power-supply-begonia-PD-9-V-charging-with-the-SMB135.patch` (`mtk_battery.h`, `mtk_battery_manager.c`: PD 9V + DualSwitchCharging MT6360 1.7A + SMB1351 1.8A)
  - `0110-arm64-dts-mediatek-mt6785-xiaomi-begonia-Sink-9-V-fr.patch` (DTS: sink PDO 9V no TCPC/Type-C)
  - `0111-power-supply-begonia-End-parallel-charging-on-batter.patch` (`mtk_battery.h`, `mtk_battery_manager.c`: fim de carga paralela)
  - `0120-power-supply-mt6360_charger-IR-compensation-own-char.patch` (`mt6360_charger.c`: compensação IR, ADC IBAT próprio, IEOC 0)
  - `0121-arm64-dts-mediatek-mt6785-xiaomi-begonia-MT6360-IR-c.patch` (DTS: parâmetros de compensação IR do MT6360)
  - `0122-power-supply-smb1351_charger-identify-on-start-float.patch` (`smb1351_charger.c`: identificação no boot e float voltage)
  - `0123-power-supply-begonia-CV-4.33-V-stock-end-of-parallel.patch` (`mtk_battery.h`, `mtk_battery_manager.c`: CV 4.33V e encerramento stock)
  - `0131-power-supply-mtk_battery-show-the-real-SOC-again-aft.patch` (`mtk_battery_algo.c`: recupera UI SOC real após queda de tensão sob carga)
  - `0132-power-supply-mt6359-lbat-throttle-low-battery-voltag.patch` (`mt6397-core.c`, `mt6359-lbat-throttle.c`: adiciona `CONFIG_MT6359_LBAT_THROTTLE`, limita CPU/GPU abaixo de 3.25V/3.1V)
- **NOTA DE CONFLITO COM NOSSO PATCH `0021`:**
  - Nosso repositório possui `~/begonia-pmos-wifi/patches/0021-power-supply-mt6359-fgadc-invert-current-polarity.patch` (marcado como **ALREADY APPLIED IN 6.16.4 — DO NOT REAPPLY**). Ele modifica `drivers/power/supply/mt6359-fgadc.c` (`CONFIG_BATTERY_MT6359_FGADC=y`).
  - O stack Nura acima (`0109`, `0111`, `0123`, `0131`) **não usa `mt6359-fgadc`**; ele depende do driver downstream portado `mtk_battery` (`CONFIG_BATTERY_MT6359=m`), introduzido pelos patches base do Nura `0003`, `0007`, `0010`, `0011`, `0012`, `0013`, `0021`, `0025`, `0028`, `0035`, `0039`, `0064` e `0113`.
  - **Regra obrigatória de integração:**
    1. **NUNCA reaplicar** nosso `0021-power-supply-mt6359-fgadc-invert-current-polarity.patch` (inverteria novamente o sinal de `current_now`).
    2. **NÃO habilitar** `CONFIG_BATTERY_MT6359_FGADC` e `CONFIG_BATTERY_MT6359` simultaneamente (ambos disputam os registradores FGADC do MT6359).
    3. Para usar os patches `0109`/`0111`/`0123`/`0131` como estão, migre primeiro para o stack `mtk_battery` do Nura (desabilitando `CONFIG_BATTERY_MT6359_FGADC`). Os patches `0106`–`0108`, `0110`, `0120`–`0122` e `0132` (`SMB1351`, `MT6360` e `LBAT`) são independentes de `mtk_battery_algo.c`, mas a ativação automática do SMB1351 em 9V exige o coordenador (`mtk_battery_manager` ou equivalente).

---

## 4. HW Video Decode (`VCODEC`) + Mesa Panfrost Detile

- **Licenças:**
  - Kernel patches + `extmod/vcodec`: **GPL-2.0-only**
  - `sources/begonia-vcodec/`: **MIT** (Kreata Media)
  - `sources/packages/mesa/` (`0101`–`0103`): **MIT** (Mesa `MIT AND SGI-B-2.0 AND BSL-1.0`)
  - Chroot `vpud` gerado localmente: **Proprietário** (extraído do aparelho do usuário — **NÃO commitar**)
- **Kernel patches (`series-vcodec.txt`, em `sources/kernel/`):**
  - `0100-arm64-dts-mediatek-mt6785-xiaomi-begonia-add-the-VCU.patch` (DTS: nó VCU)
  - `0101-arm64-dts-mediatek-mt6785-xiaomi-begonia-add-the-vid.patch` (DTS: nó video decoder)
  - `0102-arm64-dts-mediatek-mt6785-add-the-subsys-clock-of-th.patch` (DTS/clock: clock do subsistema VDEC)
- **Out-of-tree modules (`begonia-extmod-20261228.tar.xz`):**
  - Diretório interno: `begonia-extmod-20261228/vcodec/` (`m2m`, `vcu`, `vcodec`, `ion`)
  - Alvos Make: `make KDIR=<kbuild> m2m vcu vdec ion` (produz `v4l2-mem2mem.ko`, `mtk_vcu.ko` -> `/dev/vcu`, `mtk-vcodec-dec.ko`, `begonia_ion.ko` -> `/dev/ion`)
  - Requer `CONFIG_VIDEOBUF2_CORE`, `CONFIG_VIDEOBUF2_V4L2`, `CONFIG_VIDEOBUF2_DMA_CONTIG`, `CONFIG_VIDEOBUF2_MEMOPS`, `CONFIG_VIDEOBUF2_VMALLOC`.
- **Userspace (`sources/begonia-vcodec/`):**
  - `dist/begonia-vpud.service`, `dist/begonia-vpud.sh`, `make-vpud-root.sh`, `NOTES.md`
  - Nota: `begonia-vpud.sh` usa `libpropshim.so` compilado de `sources/begonia-gps/propshim/propshim.c`.
- **Mesa (`sources/packages/mesa/`):**
  - `APKBUILD` (`mesa 26.3.2-r54`)
  - `0101-panfrost-mtk-detile-recursion.patch`
  - `0102-panfrost-mtk-refresh-shadow-on-bind.patch`
  - `0103-panfrost-mtk-detile-source-height.patch`
- **Blobs (NÃO commitar):** saída de `make-vpud-root.sh` (`linker`, `vpud`, libs 32-bit de `system.bin`/`vendor.bin`).

---

## 5. NPU (`APU 2.0` / VPU — 2x Vision P6)

- **Licenças:**
  - Kernel patch + `extmod/vpu`: **GPL-2.0-only**
  - `sources/begonia-vpu/`: **MIT** (Kreata Media)
- **Kernel patch (`series-vpu.txt`, em `sources/kernel/`):**
  - `0119-arm64-dts-mediatek-mt6785-VPU-node-begonia-VPU-suppl.patch` (`mt6785.dtsi` + `mt6785-xiaomi-begonia.dts`: nó VPU e reguladores)
- **Out-of-tree module (`begonia-extmod-20261228.tar.xz`):**
  - Diretório interno: `begonia-extmod-20261228/vpu/` (`Kbuild`, `mt6785_vpu.c`, `mt6785_vpu_uapi.h`)
  - Alvo Make: `make KDIR=<kbuild> vpu` -> produz `mt6785_vpu.ko` (`/dev/vpu`, ligado sob demanda)
- **Userspace (`sources/begonia-vpu/driver/`):**
  - `vpuctl.c` (ferramenta de teste estática: `aarch64-linux-gnu-gcc -static -O2 -o vpuctl vpuctl.c`)
  - `dist/90-begonia-vpu.rules` (regra udev para `/dev/vpu`)
- **Firmware:** o bootloader stock (LK) já carrega o firmware da VPU na memória durante o boot — nenhum blob adicional no rootfs ou git.

---

## 6. FM Radio / BT HFP (SCO/CVSD)

- **Licenças:**
  - Kernel patches + `extmod/wifi/fmradio`: **GPL-2.0-only**
  - `sources/begonia-wifi/`: **MIT** (Kreata Media)
- **Kernel patches (`series-fm-bt-hfp.txt`, em `sources/kernel/`):**
  - `0054-ASoC-mediatek-mt6785-mt6359-Add-the-CONNSYS-I2S-back.patch` (`sound/soc/mediatek/mt6785/mt6785-mt6359.c`: back-end CONNSYS_I2S -> UL2 para captura FM)
  - `0129-arm64-dts-mediatek-mt6785-xiaomi-begonia-BT-SCO-thro.patch` (DTS: link `mediatek,btcvsd` para BT SCO)
  - `0130-ASoC-mediatek-mt6785-mt6359-BTCVSD-front-end.patch` (`sound/soc/mediatek/mt6785/mt6785-mt6359.c`: front-end BTCVSD não-DPCM como último link PCM)
- **Out-of-tree module (`begonia-extmod-20261228.tar.xz`):**
  - Diretório interno: `begonia-extmod-20261228/wifi/fmradio/` -> produz `fmradio_drv.ko` (MT6631)
  - Alvo Make: `make KDIR=<kbuild> fm` (depende de `btif`, `connadp`, `wmt` e `bt`)
- **Userspace (`sources/begonia-wifi/`):**
  - Ferramentas C (`tools/`): `fm_tool.c`, `bt_bridge.c`, `sco_bridge.c`, `sco_bridge.h`, `cvsd.c`, `cvsd.h`
  - Serviços e app FM: `dist/70-begonia-fm.rules`, `dist/fm-radio`, `dist/begonia-bt.service`, `fmapp/begonia-fm-radio`, `fmapp/org.begonia.FmRadio.desktop`, `fmapp/org.begonia.FmRadio.svg`
- **AVISO DE DEPENDÊNCIA ASoC:**
  - Tanto `0054` quanto `0130` alteram `sound/soc/mediatek/mt6785/mt6785-mt6359.c` e assumem o machine driver ASoC já atualizado pelos patches das Fases A/B/C (`0038`, `0040`, `0043`, `0063`), além do driver `mtk-btcvsd-snd` e dos arquivos ALSA UCM2 (`sources/begonia-audio/`).
  - Aplicar `0054` ou `0130` sem esse stack ASoC causará rejeição de patch (*hunk failure*) ou quebra na enumeração dos dispositivos PCM do áudio principal.
