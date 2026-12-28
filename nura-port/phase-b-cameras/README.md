# Nura Phase B — 5 Câmeras + `libcamera` GPU SoftISP (`xiaomi-begonia`, kernel `6.16.4`)

Pacote de preparação local para portar o subsistema completo de **5 câmeras + foco automático (DW9800) + `libcamera` GPU SoftISP** do projeto **Nura** para o kernel `6.16.4` do Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`).

---

## Créditos e Licenciamento

- **Autoria original:** **Kreata Media** (`darkonline/nura-xiaomi-begonia`, `<1619372+darkonline@users.noreply.github.com>`).
- **Preservação de atribuição:** Todos os 26 patches em `patches/` foram copiados diretamente de `~/nura-xiaomi-begonia-study/sources/kernel/` sem alteração dos cabeçalhos originais (`From:`, `Date:`, `Subject:`, mensagens de commit e comentários SPDX).
- **Separação de licenças:**
  - **Kernel (`patches/`, `mt6785-xiaomi-begonia-cameras.dtsi`):** **`GPL-2.0-only` / `GPL-2.0`** (drivers Linux em `drivers/i2c/busses/`, `drivers/media/i2c/`, `drivers/media/platform/mediatek/camsv/`, `drivers/media/v4l2-core/` e Device Tree). Mantidos estritamente separados de código userspace/MIT.
  - **Userspace (`libcamera`):** **`LGPL-2.1-or-later AND GPL-2.0-or-later`** (mantido fora deste diretório, referenciado em `~/nura-xiaomi-begonia-study/sources/packages/libcamera/`).

---

## Conteúdo deste diretório

| Arquivo / Pasta | Descrição |
| --- | --- |
| `patches/` | 26 patches de kernel (`0073`–`0135`) cobrindo `i2c-mt65xx` multi-channel + ATF resume, `mtk_camsv_mt6785` (SENINF + CAMSV0/CAMSV1 + C-PHY + MTISP packed 10-bit), 5 sensores (`ov8856`, `s5k3t1`, `gc2375`, `s5kgw1`, `gc5035`) e motor de foco `dw9719`/`dw9800`. |
| `series` | Ordem exata de aplicação dos 26 patches. |
| `mt6785-xiaomi-begonia-cameras.dtsi` | Device Tree consolidado final com `&soc` (`camsv@1a050000`), reguladores fixos (`cam0_*`, `cam1_*`, `cam4_*`), `&mt6359_vcamio_ldo_reg`, `&i2c2`, `&i2c4`, `&i2c7`, `&camsv` (5 endpoints) e `&pio` (GPIOs `93, 94, 114–125, 195–199`). **Totalmente disjunto** dos DTSIs locais `0019` (áudio/`i2c6`), `0020` (IR/`pwm0`) e `0022` (LVTS/eFuse). |
| `kconfig.fragment` | Fragmento Kconfig com `CONFIG_VIDEO_MTK_CAMSV_MT6785=m`, os 5 sensores, `CONFIG_VIDEO_DW9719=m`, `CONFIG_I2C_MT65XX=y` e stack V4L2/Media Controller/VB2. |

### Notas importantes sobre os patches

1. **Patches mistos (DTS + C):**
   - `0080-i2c-mt65xx-restore-a-multi-channel-controller-after-.patch` altera `drivers/i2c/busses/i2c-mt65xx.c` **e** `arch/arm64/boot/dts/mediatek/mt6785-xiaomi-begonia.dts` (`reg` e `mediatek,secure-id = <7>` do `i2c7`).
   - `0134-media-i2c-ov8856-full-resolution-3264x2448-at-24-MHz.patch` altera `drivers/media/i2c/ov8856.c` **e** `arch/arm64/boot/dts/mediatek/mt6785-xiaomi-begonia.dts` (`link-frequencies = /bits/ 64 <644000000 360000000>` no `ov8856`).
   - Ao usar `mt6785-xiaomi-begonia-cameras.dtsi` no lugar da série DTS monolítica do Nura, aplique apenas os hunks de `drivers/` nesses dois patches (ex.: `git apply --include='drivers/*' <patch>`), pois as alterações de DTS já estão consolidadas no `.dtsi`.
2. **Patches deliberadamente excluídos (outros subsistemas):**
   - `0072` (GPS LNA slew-rate) — **não copiado**
   - `0078` (ASoC MT6785 DL1 → I2S3) — **não copiado**
   - `0094` (ASoC MT6785 32-bit memif) — **não copiado**

---

## Mapa das 5 Câmeras no Hardware (`xiaomi-begonia`)

| Papel | Sensor | Barramento I2C | Endereço | CSI / SENINF | Lanes / PHY | MCLK / GPIO |
| --- | --- | --- | --- | --- | --- | --- |
| Principal (64 MP) | Samsung `s5kgw1` (+ `dw9800` @ `0x0c`) | `i2c2` (ATF id 2) | `0x2d` | CSI port 0 | 3 trios C-PHY | `CMMCLK0` / GPIO116 (`24 MHz`) |
| Frontal (20 MP) | Samsung `s5k3t1` | `i2c4` (ATF id 4) | `0x2d` | CSI port 2 (MIPI sw=0) | 4-lane D-PHY | `CMMCLK2` / GPIO120 (`24 MHz`) |
| Ultra-wide (8 MP) | OmniVision `ov8856` | `i2c7` (ATF id 7) | `0x10` | CSI port 2 (MIPI sw=1) | 2-lane D-PHY | `CMMCLK4` / GPIO196 (`24 MHz`) |
| Macro (2 MP) | GalaxyCore `gc2375` | `i2c4` (ATF id 4) | `0x17` | CSI port 1B (port 6) | 1-lane D-PHY | `CMMCLK1` / GPIO117 (`24 MHz`) |
| Profundidade (2 MP) | GalaxyCore `gc5035` | `i2c7` (ATF id 7) | `0x37` | CSI port 1A (port 5, CAMSV0/1) | 1-lane D-PHY | `CMMCLK3` / GPIO121 (`26 MHz`) |

---

## Userspace: `libcamera` GPU SoftISP (referência Nura)

Os fontes do pacote `libcamera` (`0.8.0`, `APKBUILD` + patches + tuning YAMLs) ficam em:
`~/nura-xiaomi-begonia-study/sources/packages/libcamera/`

### Patches de `libcamera` (em ordem de aplicação no `APKBUILD`)

**Base postmarketOS / SoftISP:**
- `0001-libcamera-software_isp-Allow-limiting-output-sizes.patch`
- `0002-libcamera-Add-quad-Bayer-CFA-layout-support.patch`
- `0001-libcamera-simple-Enable-softISP-for-the-Pinephone.patch`
- `0002-libcamera-simple-Skip-hwISP-formats-if-swISP-is-acti.patch`

**Específicos Nura (`begonia` / MediaTek CAMSV / GPU debayer / Contrast AF):**
- `101-libcamera-Add-MediaTek-CAMSV-and-OV8856.patch`
- `102-libcamera-Add-Samsung-S5K3T1.patch`
- `103-libcamera-Add-GalaxyCore-GC2375.patch`
- `104-libcamera-Add-Samsung-S5KGW1.patch`
- `105-libcamera-software-ISP-contrast-auto-focus.patch`
- `106-ipa-softisp-af-keep-the-sweep-off-the-lens-end-stops.patch`
- `107-libcamera-Add-GalaxyCore-GC5035-sensor-helper-and-pr.patch`
- `108-ipa-softisp-af-stop-the-coarse-sweep-past-the-peak-p.patch`
- `109-libcamera-software_isp-GPU-debayer-for-14-bit-unpacked.patch`
- `110-libcamera-MediaTek-packed-10-bit-Bayer-MTISP.patch`
- `111-ipa-softisp-af-statistics-every-second-frame-local-refocus.patch`
- `112-software_isp-debayer_egl-statistics-over-the-visible-part.patch`
- `113-pipeline-simple-viewfinder-default-smallest-mode-1080p.patch`
- `114-software_isp-af-window-from-AfWindows-tap-to-focus.patch`
- `115-software_isp-GPU-debayer-noise-reduction-and-sharpening.patch`
- `116-ipa-libipa-awb-report-gains-on-frames-without-statistics.patch`

### Arquivos de tuning YAML instalados em `/usr/share/libcamera/ipa/softisp/`

- **Específicos do `xiaomi-begonia` (5 sensores):**
  - `s5kgw1.yaml`
  - `s5k3t1.yaml`
  - `ov8856.yaml`
  - `gc2375.yaml`
  - `gc5035.yaml`
- **Demais YAMLs no `APKBUILD`:** `hi846.yaml`, `imx355.yaml`, `imx363.yaml`, `imx371.yaml`, `imx376.yaml`, `imx519.yaml`, `imx800.yaml`, `imx858.yaml`, `s5k3l6xx.yaml`, `s5kjn1.yaml`.

---

## Validação no Dispositivo (após build e boot da Fase B)

1. **Verificar probe do kernel e topologia Media Controller:**
   ```sh
   dmesg | grep -iE 'camsv|seninf|s5kgw1|s5k3t1|ov8856|gc2375|gc5035|dw9719|dw9800|i2c-mt65xx'
   media-ctl -p -d /dev/media0
   ```
2. **Listar todas as 5 câmeras no `libcamera`:**
   ```sh
   cam -l
   ```
   Saída esperada: 5 câmeras enumeradas (`s5kgw1`, `ov8856`, `s5k3t1`, `gc2375`, `gc5035`), com `s5kgw1` associada à lente `dw9719`/`dw9800`.
3. **Testar captura de frames com SoftISP (ex. 10 frames por sensor):**
   ```sh
   # Substitua <IDX> por 1..5 conforme a numeração retornada por `cam -l`
   cam -c 1 --capture=10 --file=/tmp/cam1-#.ppm
   cam -c 2 --capture=10 --file=/tmp/cam2-#.ppm
   cam -c 3 --capture=10 --file=/tmp/cam3-#.ppm
   cam -c 4 --capture=10 --file=/tmp/cam4-#.ppm
   cam -c 5 --capture=10 --file=/tmp/cam5-#.ppm
   ```
4. **Validar persistência pós-suspend (patch `0080` — I2C2/I2C4/I2C7 shadow mode via ATF):**
   - Suspender o aparelho e acordar (`rtcwake` ou botão power).
   - Repetir `cam -c 1 --capture=5` e confirmar ausência de timeouts `INTR_STAT 0` no `dmesg`.
5. **Validar foco automático (S5KGW1 + DW9800) e app gráfico:**
   - Testar preview/captura em `qcam` ou `gnome-snapshot` (tap-to-focus via `AfWindows`, patch `114`).
