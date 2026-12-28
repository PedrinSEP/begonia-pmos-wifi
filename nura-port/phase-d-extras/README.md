# Nura Phase D — Extras (Modem 4G, GPS, Fast Charge 18W SMB1351, VCODEC, VPU, FM/BT HFP)

Preparação **local, modular e livre de blobs** para portar os subsistemas avançados ("Phase D") do projeto **Nura (`darkonline/nura-xiaomi-begonia`)** para o `xiaomi-begonia` (kernel `6.16.4`, postmarketOS).

> [!IMPORTANT]
> **Pré-requisito obrigatório:** Esta fase só deve ser aplicada **após as Fases A, B e C** estarem compiladas, instaladas e estáveis em silício real (base DTS, Wi-Fi/BT CONNSYS/WMT, áudio ASoC `mt6785-mt6359` e carregamento/bateria base).

---

## Créditos e Conformidade de Licenças (Zero Blobs)

Baseado no trabalho upstream da **Kreata Media** (`darkonline/nura-xiaomi-begonia`, snapshot local `04ce6ff`, `begonia-extmod-20261228`):

| Camada / Componente | Licença | Origem / Autoria | Regra de Staging |
|---|---|---|---|
| Patches de kernel (`sources/kernel/*.patch`) | **GPL-2.0-only** | Kreata Media / Linux kernel | Manter estritamente **GPL-2.0-only** (não relicenciar para GPL-3.0). |
| Módulos out-of-tree (`extmod/ccci`, `gps_drv`, `fmradio`, `vcodec`, `vpu`) | **GPL-2.0-only** | Kreata Media / MediaTek BSP | **NÃO copiar `begonia-extmod-*.tar.xz` para o git** (~3,9 MB); referenciar por tag/SHA-512 no build (`APKBUILD`). |
| Ferramentas e serviços userspace (`begonia-modem`, `begonia-gps`, `begonia-vcodec`, `begonia-vpu`, `begonia-wifi`) | **MIT** | Kreata Media (`Copyright (c) 2026 Kreata Media`) | Preservar `LICENSE` original em qualquer cópia ou fork. |
| Plugin `mtk-ccci` no `ModemManager` (`packages/modemmanager`) | **GPL-2.0-or-later** & **LGPL-2.1-or-later** | Jan Benedikt (`karagos01/plinius-mainline`) + ajustes Kreata Media | Empacotar via `APKBUILD` dedicado (plugin embutido no MM >= 1.25). |
| Patches Mesa Panfrost detile (`packages/mesa` `0101`–`0103`) | **MIT** | Kreata Media / Mesa3D | Aplicar sobre `main/mesa` no `APKBUILD`. |
| **Blobs proprietários** (`mnld`, `vpud`, linker 32-bit Bionic, libs `vendor/system`, NVRAM/GPS, firmware modem/VPU) | **Proprietário (MediaTek / Xiaomi)** | Backup do próprio aparelho (`~/begonia-backup/user/{system,vendor}.bin` e partições stock) | **ZERO BLOBS NO GIT.** Gerar chroots/firmwares apenas localmente via `make-root.sh`, `make-vpud-root.sh` ou extração direta no dispositivo. |

---

## Estrutura deste diretório (`phase-d-extras/`)

- [`MANIFEST.md`](MANIFEST.md) — Manifesto completo com caminhos exatos, versões `extmod`, SHA-512, dependências e avisos de conflito.
- [`kconfig-extras.fragment`](kconfig-extras.fragment) — Fragmento Kconfig consolidado para habilitar os subsistemas da Fase D no kernel `6.16.4`.
- Listas leves de patches (somente referências open-source, sem duplicar `.patch` nem `.tar.xz`):
  - [`series-modem.txt`](series-modem.txt) — Modem 4G LTE + SMS + Dados (`0048`–`0051`)
  - [`series-gps.txt`](series-gps.txt) — GPS / GNSS (`0070`, `0072`)
  - [`series-fastcharge.txt`](series-fastcharge.txt) — Fast Charging 18W SMB1351 + Fuel Gauge + LBAT (`0106`–`0111`, `0120`–`0123`, `0131`–`0132`)
  - [`series-vcodec.txt`](series-vcodec.txt) — HW Video Decode VCODEC + Mesa Panfrost (`0100`–`0102` + Mesa `0101`–`0103`)
  - [`series-vpu.txt`](series-vpu.txt) — NPU / APU 2.0 (`0119`)
  - [`series-fm-bt-hfp.txt`](series-fm-bt-hfp.txt) — FM Radio + BT HFP/SCO (`0054`, `0129`–`0130`)

---

## Avisos Críticos antes de compilar

1. **Conflito de Fuel Gauge (`0021` vs `mtk_battery`):**
   Nosso repositório atual usa `mt6359-fgadc` (onde `patches/0021-power-supply-mt6359-fgadc-invert-current-polarity.patch` **já está aplicado em 6.16.4 — NÃO reaplicar**). Os patches Nura `0109`, `0111`, `0123` e `0131` atuam sobre o driver `mtk_battery` / `mtk_battery_manager` (introduzido em `0003`/`0007`/`0010`–`0013` do Nura). Escolha **um único** fuel gauge: migre para `CONFIG_BATTERY_MT6359=m` (desabilitando `CONFIG_BATTERY_MT6359_FGADC`) **ou** porte a coordenação SMB1351 separadamente. Nunca misture ambos no mesmo kernel.
2. **Dependência ASoC (FM Radio e BT HFP):**
   Os patches `0054` (CONNSYS I2S para FM) e `0130` (front-end BTCVSD para BT HFP) modificam `sound/soc/mediatek/mt6785/mt6785-mt6359.c`. Eles dependem do stack ASoC base (`0038`, `0040`, `0043`, `0063`), do `mtk-btcvsd-snd` e dos perfis UCM2 (`sources/begonia-audio`). Não aplique `0054`/`0130` antes do áudio base estar funcional.

---

## Ordem recomendada de Build e Bring-up (pós-Fases A/B/C)

Siga da menor para a maior superfície de risco, validando cada etapa antes da próxima:

1. **NPU (`APU 2.0` / VPU)** — *baixo risco, isolado*
   - Aplicar `series-vpu.txt` (`0119`), compilar `extmod` alvo `vpu` (`mt6785_vpu.ko`), compilar `vpuctl` estático (`begonia-vpu/driver/vpuctl.c`) e instalar regra udev `90-begonia-vpu.rules`.
   - Validar `/dev/vpu` e teste de energia/firmware (carregado pelo bootloader LK) via `vpuctl`.
2. **Fast Charging 18W (`SMB1351`) + LBAT Throttle** — *médio risco, requer atenção ao fuel gauge*
   - Resolver primeiro a escolha `mtk_battery` vs `mt6359-fgadc` (ver aviso acima).
   - Aplicar `series-fastcharge.txt` (`0106`–`0111`, `0120`–`0123`, `0131`–`0132`) + habilitar `CONFIG_CHARGER_SMB1351=m`, `CONFIG_CHARGER_MT6360=y`, `CONFIG_MT6359_LBAT_THROTTLE=y`.
   - Validar negociação USB-PD 9V, corrente paralela (MT6360 + SMB1351), corte a 4.25V/4.33V e estabilidade térmica.
3. **FM Radio & BT HFP/SCO** — *depende do ASoC + CONNSYS/WMT das Fases A/B/C*
   - Aplicar `series-fm-bt-hfp.txt` (`0054`, `0129`–`0130`), compilar `extmod` alvo `fm` (`fmradio_drv.ko`), compilar `fm_tool` e `bt_bridge` (`begonia-wifi/tools/`).
   - Validar sintonia FM (com fone P2 como antena) e áudio SCO/CVSD em chamadas Bluetooth.
4. **GPS / GNSS** — *depende de WMT/CONNSYS + chroot local sem blobs no git*
   - Aplicar `series-gps.txt` (`0070`, `0072`), habilitar `CONFIG_GNSS=m`, compilar `extmod` alvo `gps` (`gps_drv.ko` -> `/dev/stpgps`).
   - Compilar `propshim.c` (32-bit ARM), gerar chroot local do `mnld` com `begonia-gps/make-root.sh` a partir do backup do aparelho e subir `begonia-mnld.service` + `begonia-gnss.service` (ponte NMEA -> GeoClue).
5. **HW Video Decode (`VCODEC`) + Mesa Panfrost Detile** — *depende de `vpud` local + Mesa custom*
   - Aplicar `series-vcodec.txt` (`0100`–`0102`), habilitar `CONFIG_VIDEOBUF2_*`, compilar `extmod` alvos `m2m vcu vdec ion`.
   - Gerar chroot local do `vpud` com `begonia-vcodec/make-vpud-root.sh` (reutilizando `libpropshim.so`) e subir `begonia-vpud.service`.
   - Compilar pacote `mesa` com `0101`–`0103` (`packages/mesa`) para suportar *detile* MTK no Panfrost.
6. **Modem 4G LTE + SMS + Dados** — *maior complexidade, deixar por último*
   - Aplicar `series-modem.txt` (`0048`–`0051`), habilitar `CONFIG_WWAN=m` e `CONFIG_WWAN_DEBUGFS=y`, compilar `extmod` alvo `ccci`.
   - Compilar daemons estáticos `md_fsd`, `md_rpcd`, `ccci_mdinit`, `at_chat` (`begonia-modem/`) e instalar serviços systemd/OpenRC.
   - Compilar pacote `modemmanager` com plugin embutido `mtk-ccci` (`packages/modemmanager`) e validar registro LTE, SMS e dados via `ccmni0`.
