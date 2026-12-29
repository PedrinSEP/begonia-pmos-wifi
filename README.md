# begonia-pmos-wifi — postmarketOS no Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`)

> **Idioma / Language:** **Português (padrão)** | [English](README.en.md) | [Documentação original em espanhol](docs/ORIGINAL-README.es.md)
>
> **Para agentes de IA:** leia primeiro [AGENTS.md](AGENTS.md) e [docs/HANDOFF-COMPLETO.md](docs/HANDOFF-COMPLETO.md).

Projeto comunitário para rodar **postmarketOS edge (kernel mainline `6.16.4`)** no **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MediaTek MT6785)** com drivers nativos/out-of-tree, Device Tree atualizado e interface **KDE Plasma Mobile + apps GNOME `GTK4`/`libadwaita`** otimizada para toque.

---

## Status Atual do Hardware (verificado em silício real)

| Subsistema | Status | Driver / Implementação | Observações |
|---|---|---|---|
| **Tela & GPU** | ✅ Funcionando | `nt36672a` + `lm36274` + `panfrost` (Mali-G76) | `1080x2340@60`, escala `2` (`540x1170` lógico) |
| **Touch** | ✅ Funcionando | `novatek-nvt-ts-spi` (`spi1.0`) | Para painel Tianma, ver swap de firmware em [ORIGINAL-README.es.md](docs/ORIGINAL-README.es.md) |
| **Wi-Fi (2.4 & 5 GHz)** | ✅ Funcionando | `mtk-vendor-btif` + `wmt_drv` + `wlan_gen4m` | Blobs na raiz de `/lib/firmware/` (não em `mediatek/`) |
| **Bluetooth 5.0** | ✅ Funcionando | `bt_mtk_wmt.ko` (`BlueZ` `hci0`) | Com fix `0x0c77` + ordem de boot via `10-bt.conf` |
| **Alto-falante (Speaker)** | ✅ Funcionando | `mt6785_afe_begonia.ko` + `tfa9874_begonia.ko` | Som cristalino confirmado ao vivo; persiste em cold reboot |
| **IR Blaster (controle remoto)** | ✅ Funcionando | `pwm-mediatek` + `pwm-ir-tx` (`GPIO 26` / `PWM_0`) | `/dev/lirc0` auto-carregado; burst 38 kHz testado |
| **Bateria & USB-C** | ⚠️ Parcial | `mt6359-fgadc` + `mt6360-chg` / `tcpm` | Carrega normal (`Charging`); `upower` às vezes mostra `discharging` por sinal invertido em `current_now` |
| **Fones P2 (`HPL`/`HPR`)** | ✅ Funcionando! | `mt6359_begonia.ko` + `begonia-audio-out hp` | **Som real confirmado no P2!** Earpiece (`rcv`) pronto para teste; falta `accdet` no DT para troca automática |
| **Microfones (`AIN0`/`AIN2`)** | 🧪 Compilado (PC) | `audio-mt6785-mic/mt6785_afe_begonia_mic.c` | `VUL12` + `AFE_CONN21/22` + `IRQ1` compilado (`enable_hw=0` seguro); falta instalar/testar no aparelho |
| **Detecção de fone (ACCDET)** | 🧪 Compilado (PC) | `mt6359-accdet.ko.zst` (de `ksrc`) | Compilado com sucesso no `6.16.4`; falta wiring DT e teste físico |
| **Sensores térmicos** | 🧪 Compilado (PC) | `lvts_thermal.ko.zst` + `auxadc_thermal.ko.zst` | `6.16.4` já possui `mediatek,mt6785-lvts` nativo; pronto para teste |
| **Sensores (IIO)** | ✅ Funcionando | `bmi120` (accel+gyro), `ak09918` (mag), `stk3310` (prox/luz) | — |
| **NFC / Haptic / Teclas / RTC** | ✅ Funcionando | `nxp-nci-i2c`, `regulator-haptic`, `mt6779-keypad`, `rtc_mt6397` | — |
| **Sensor de digital (`fp_wakeup`)** | ❌ Não suportado | `fp-wakeup/fp_wakeup.c` (testado e descarregado) | `GPIO4` / `IRQ31` fica em `0` sem inicialização SPI via TEE proprietário (`Trustonic`/`Beanpod`) |
| **Câmera** | 🟡 Parcial (só I2C) | `ov8856.ko.zst` + `ov02a10.ko.zst` compilados | Falta `seninf` + `camsys` V4L2/ISP para MT6785 — ver [CAMERA-STATUS.md](docs/CAMERA-STATUS.md) |
| **Modem 4G / Ligações** | ❌ Fora do escopo | — | Exige IPC proprietário MediaTek `CCCI` |

---

## Estrutura do Repositório

```text
.
├── AGENTS.md                         # Guia rápido e regras obrigatórias para agentes de IA
├── CHANGELOG.md                      # Histórico cronológico de marcos verificados
├── README.md                         # Este guia (Português - padrão)
├── README.en.md                      # Espelho completo em Inglês
├── audio-mt6785/                     # Driver ALSA PCM/AFE MT6785 (DL1 + APLL2 + MT_SYSIRQ 184)
├── audio-mt6785-mic/                 # Driver experimental captura VUL12/UL1 (enable_hw=0 seguro)
├── tfa9874-begonia/                  # Driver SmartPA NXP TFA9874 (sequência de fábrica + keepalive)
├── mt6359-begonia/                   # Driver analógico MT6359 (fones P2 HPL/HPR + earpiece RCV + SGEN)
├── bt-mtk-wmt/                       # Driver nativo BlueZ bt_mtk_wmt.c (com fix HCI 0x0c77)
├── fp-wakeup/                        # Experimento KEY_WAKEUP (não funcional sem TEE)
├── scripts/                          # Scripts sincronizados do celular (gestos Android, KWin, agy-rc, .deb)
├── packaging/                        # Gerador reproduzível de zips fastboot + TWRP
├── patches/
│   ├── 0019-mt6785-xiaomi-begonia-audio-i2c6.dtsi   # Áudio AFE + i2c6 TFA9874 + pinmux + vaud18
│   ├── 0020-mt6785-xiaomi-begonia-ir-tx.dtsi        # IR Blaster pwm-ir-tx (GPIO 26 / PWM_0)
│   └── 0021-power-supply-mt6359-fgadc-invert-current-polarity.patch  # Fix sinal current_now (upower)
├── configs/                          # Snippets verificados do sistema host
│   ├── modprobe.d/                   # enable_hw=1 e always_on=1
│   ├── systemd/mediatek-wifi.service.d/10-bt.conf   # Ordem correta Wi-Fi -> BT no boot
│   ├── udev/99-lirc.rules            # Permissão 0660 root:plugdev em /dev/lirc0
│   └── xdg-desktop-portal/portals.conf              # FileChooser GNOME para apps GTK/Flatpak
├── docs/
│   ├── HANDOFF-COMPLETO.md           # Referência técnica completa (PT-BR)
│   ├── HANDOFF-COMPLETE.en.md        # Referência técnica completa (EN)
│   ├── MOBILE-UX-E-APPS.md           # Auditoria mobile, apps libadwaita, gesto voltar (PT-BR)
│   ├── MOBILE-UX-AND-APPS.en.md      # Auditoria mobile, apps libadwaita, gesto voltar (EN)
│   ├── PESQUISA-DRIVERS-BEGONIA.md   # Pesquisa original + status atualizado
│   └── ORIGINAL-README.es.md         # README original do fork (referência histórica / CI / Tianma)
└── .github/workflows/                # Workflows GitHub Actions (imagem completa, drivers, DTB)
```

---

## Como Compilar Rápido (Local — ~15 segundos)

Em vez de esperar builds longos no GitHub Actions, dá para compilar qualquer módulo localmente usando o `chroot_native` do `pmbootstrap` (com `linux-6.16.4` preparado em `/tmp/ksrc` e `aarch64-alpine-linux-musl-gcc`):

```bash
CHROOT=~/.local/var/pmbootstrap/chroot_native
DRV=mt6359-begonia   # ou audio-mt6785 / tfa9874-begonia

sudo mkdir -p "$CHROOT/tmp/$DRV"
sudo cp -r "$DRV"/* "$CHROOT/tmp/$DRV/"
sudo chroot "$CHROOT" /bin/sh -c "
  set -e
  cd /tmp/$DRV
  make -C /tmp/ksrc M=/tmp/$DRV ARCH=arm64 CROSS_COMPILE=aarch64-alpine-linux-musl- KBUILD_MODPOST_WARN=1 modules
  zstd -f -19 *.ko
"
```

> **Vermagic obrigatório:** `6.16.4 SMP preempt mod_unload aarch64` (garantido removendo `CONFIG_LOCALVERSION` e desativando `CONFIG_LOCALVERSION_AUTO` antes do `modules_prepare`).

Para compilar via **GitHub Actions**, use:
- `.github/workflows/build-begonia-drivers.yaml` — compila `fp_wakeup`, `tfa9874_begonia`, `mt6785_afe_begonia`, `mt6359_begonia` e `mt6359`.
- `.github/workflows/build-begonia-dtb.yaml` — compila `mt6785-xiaomi-begonia.dtb` com bateria (`0004`) + áudio (`0019`) + IR (`0020`).
- `.github/workflows/build-bt-module.yaml` — compila `bt_mtk_wmt.ko`.
- `.github/workflows/build-wifi.yaml` — gera imagem completa pmOS `6.16.4` com Wi-Fi integrado + Plasma Mobile.

---

## Instalação & Flash Seguro (com Rollback)

> **Regra de ouro:** **SEMPRE** faça backup de `/dev/sdc34` (`boot`) antes de atualizar o DTB.

```bash
# Backup no celular (copie também para o PC!)
sudo dd if=/dev/sdc34 of=/home/user/boot-backup.img bs=1M status=progress

# Em fastboot (rollback ou imagem nova):
fastboot flash boot boot.img
fastboot flash vbmeta vbmeta.img   # AVB flags=2 obrigatório (flags=0 dá bootloop!)
fastboot reboot
```

Para instalar os módulos e configs no sistema vivo:
```bash
sudo cp *.ko.zst /lib/modules/6.16.4/extra/
sudo depmod -a
sudo cp configs/modprobe.d/*.conf /etc/modprobe.d/
sudo cp configs/udev/99-lirc.rules /etc/udev/rules.d/
sudo mkdir -p /etc/systemd/system/mediatek-wifi.service.d
sudo cp configs/systemd/mediatek-wifi.service.d/10-bt.conf /etc/systemd/system/mediatek-wifi.service.d/
sudo systemctl daemon-reload
```

---

## Documentação Detalhada

- **[AGENTS.md](AGENTS.md)** — resumo executivo, regras de ouro e próximos passos para qualquer agente de IA continuar o projeto.
- **[docs/HANDOFF-COMPLETO.md](docs/HANDOFF-COMPLETO.md)** — todas as descobertas de hardware, bugs resolvidos, sequências exatas de registradores e como extrair `tfa98xx.cnt` / `audio_device.xml` de `/dev/sdc39`.
- **[docs/MOBILE-UX-E-APPS.md](docs/MOBILE-UX-E-APPS.md)** — auditoria mobile/toque, trocas para apps `GTK4`/`libadwaita`, gesto de voltar animado estilo Android contextual (`KEY_ESC` vs `KEY_BACK`), fix do `xdg-document-portal` e teclado virtual.
- **[docs/PESQUISA-DRIVERS-BEGONIA.md](docs/PESQUISA-DRIVERS-BEGONIA.md)** — levantamento técnico dos periféricos do MT6785/begonia.
- **[docs/ORIGINAL-README.es.md](docs/ORIGINAL-README.es.md)** — histórico completo do build Wi-Fi/Tianma, Tailscale e armadilhas de Kconfig/APKBUILD.

---

## Créditos, Autoria e Origem (Provenance)

### 100% Autoral (`@PedrinSEP` + agentes Antigravity)
- **Drivers nativos zero-blob de áudio 4/4:** `mt6785_afe_begonia`, `mt6785_afe_begonia_mic`, `tfa9874_begonia`, `mt6359_begonia` (extração automatizada de `tfa98xx.cnt`, dual-mic estéreo `VUL12`, P2 + `ACCDET`, earpiece).
- **Conectividade, IR, Sensores & Userspace:** `bt_mtk_wmt`, DTB IR Blaster `38 kHz` (`0020`), `91-begonia-als.rules` (`tsl2591`/`stk3310`), `cheip-usb-begonia` (MTP FunctionFS seguro sem derrubar rede USB), `cheip-ir`, build CI **Skia Ganesh GLES + AFBC (`cortex-a55`)**, integração Waydroid Android 13 + **Magisk v31.1** overlay + `revanced-gms-stub` (3 KB) + fixes de compositor/toque no Cheip OS.

### Base Upstream & Patches Integrados Seletivamente (Com Atribuição Completa)
- **minorum:** forward-port Wi-Fi/connsys (`begonia-conn-wifi` @ `3a1ea769`, `mt6785-mainline/linux` MR !2 e `mt6785-mainline/firmware` MR !1).
- **Dinolek / postmarketOS:** base do workflow pmOS/Tianma (`begonia-pmos-tianma` e MR !8852).
- **Artur ([`@darkonline`](https://github.com/darkonline), Telegram `@x0cooper` / Kreata Media):** autor e mantenedor de **[`darkonline/nura-xiaomi-begonia`](https://github.com/darkonline/nura-xiaomi-begonia)** (e autor da [Issue #220](https://github.com/cheipstudio-cmyk/cheip-os/issues/220) no Cheip OS), de onde integramos seletivamente em **`nura-port/`** (creditado desde o commit inicial `83df9b6` com separação estrita `GPL-2.0-only` / `MIT` / `LGPL-2.1-or-later`) os patches de Deep Sleep SPM, câmeras + `libcamera` SoftISP, `fpcd`/`libfprint` `FPC1511` e fuel gauge `mtk_battery`.
- **[`@vicentolabs`](https://github.com/vicentolabs):** autor do port paralelo independente de Cheip OS em [`cheipstudio-cmyk/cheip-os#478`](https://github.com/cheipstudio-cmyk/cheip-os/pull/478) (referenciado por transparência; **`0` linhas de código** de `#478` foram usadas neste repositório ou na nossa PR `#481`).

## Regra de Manutenção do Repositório

Toda mudança testada e confirmada funcionando no dispositivo real deve ser imediatamente commitada, documentada (PT-BR e EN) e enviada para este repositório.
