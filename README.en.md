# begonia-pmos-wifi — postmarketOS on Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`)

> **Language / Idioma:** [Português (padrão)](README.md) | **English** | [Original Spanish docs](docs/ORIGINAL-README.es.md)
>
> **For AI agents:** read [AGENTS.md](AGENTS.md) and [docs/HANDOFF-COMPLETE.en.md](docs/HANDOFF-COMPLETE.en.md) first.

Community project running **postmarketOS edge (mainline kernel `6.16.4`)** on the **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MediaTek MT6785)** with native/out-of-tree drivers, updated Device Tree, and a touch-first **KDE Plasma Mobile + GNOME `GTK4`/`libadwaita`** setup.

---

## Current Hardware Status (verified on real silicon)

| Subsystem | Status | Driver / Implementation | Notes |
|---|---|---|---|
| **Display & GPU** | ✅ Working | `nt36672a` + `lm36274` + `panfrost` (Mali-G76) | `1080x2340@60`, scale `2` (`540x1170` logical) |
| **Touch** | ✅ Working | `novatek-nvt-ts-spi` (`spi1.0`) | For Tianma panels, see firmware swap in [ORIGINAL-README.es.md](docs/ORIGINAL-README.es.md) |
| **Wi-Fi (2.4 & 5 GHz)** | ✅ Working | `mtk-vendor-btif` + `wmt_drv` + `wlan_gen4m` | Blobs MUST live in `/lib/firmware/` root (not `mediatek/`) |
| **Bluetooth 5.0** | ✅ Working | `bt_mtk_wmt.ko` (`BlueZ` `hci0`) | Includes `0x0c77` fix + boot-order drop-in `10-bt.conf` |
| **Speaker** | ✅ Working | `mt6785_afe_begonia.ko` + `tfa9874_begonia.ko` | Crystal-clear audio confirmed live; persists across cold reboot |
| **IR Blaster** | ✅ Working | `pwm-mediatek` + `pwm-ir-tx` (`GPIO 26` / `PWM_0`) | `/dev/lirc0` auto-loads on boot; 38 kHz burst tested |
| **Battery & USB-C** | ⚠️ Partial | `mt6359-fgadc` + `mt6360-chg` / `tcpm` | Charges normally (`Charging`); `upower` may report `discharging` due to negative `current_now` sign |
| **3.5mm Jack (`HPL`/`HPR`)** | ✅ Working! | `mt6359_begonia.ko` + `begonia-audio-out hp` | **Real audio confirmed on 3.5mm jack!** Earpiece (`rcv`) ready to test; pending `accdet` DT for auto-switch |
| **Microphones (`AIN0`/`AIN2`)** | 🧪 Compiled (PC) | `audio-mt6785-mic/mt6785_afe_begonia_mic.c` | `VUL12` + `AFE_CONN21/22` + `IRQ1` compiled (`enable_hw=0` safe default); pending on-device test |
| **Headset jack detect (ACCDET)** | 🧪 Compiled (PC) | `mt6359-accdet.ko.zst` (from `ksrc`) | Compiled cleanly on `6.16.4`; pending DT wiring & physical test |
| **Thermal sensors** | 🧪 Compiled (PC) | `lvts_thermal.ko.zst` + `auxadc_thermal.ko.zst` | `6.16.4` already ships native `mediatek,mt6785-lvts`; ready to test |
| **Sensors (IIO)** | ✅ Working | `bmi120` (accel+gyro), `ak09918` (mag), `stk3310` (prox/light) | — |
| **NFC / Haptic / Keys / RTC** | ✅ Working | `nxp-nci-i2c`, `regulator-haptic`, `mt6779-keypad`, `rtc_mt6397` | — |
| **Fingerprint (`fp_wakeup`)** | ❌ Not supported | `fp-wakeup/fp_wakeup.c` (tested & unloaded) | `GPIO4` / `IRQ31` stays at `0` without SPI init via proprietary TEE (`Trustonic`/`Beanpod`) |
| **Camera** | 🟡 Partial (I2C only) | `ov8856.ko.zst` + `ov02a10.ko.zst` compiled | Missing `seninf` + `camsys` V4L2/ISP for MT6785 — see [CAMERA-STATUS.en.md](docs/CAMERA-STATUS.en.md) |
| **Cellular Modem / Calls** | ❌ Out of scope | — | Requires proprietary MediaTek `CCCI` IPC |

---

## Repository Structure

```text
.
├── AGENTS.md                         # Quick handoff & mandatory rules for AI agents
├── CHANGELOG.md                      # Chronological log of verified milestones
├── README.md                         # Portuguese guide (default)
├── README.en.md                      # English guide (this file)
├── audio-mt6785/                     # MT6785 ALSA PCM/AFE driver (DL1 + APLL2 + MT_SYSIRQ 184)
├── audio-mt6785-mic/                 # Experimental VUL12/UL1 capture driver (enable_hw=0 safe default)
├── tfa9874-begonia/                  # NXP TFA9874 SmartPA driver (factory init + keepalive)
├── mt6359-begonia/                   # MT6359 analog driver (HPL/HPR headphones + RCV earpiece + SGEN)
├── bt-mtk-wmt/                       # Native BlueZ bt_mtk_wmt.c driver (with HCI 0x0c77 fix)
├── fp-wakeup/                        # KEY_WAKEUP experiment (does not work without TEE)
├── scripts/                          # Synced device scripts (Android back gesture, KWin, agy-rc, .deb)
├── packaging/                        # Reproducible fastboot + TWRP zip builder
├── patches/
│   ├── 0019-mt6785-xiaomi-begonia-audio-i2c6.dtsi   # AFE + i2c6 TFA9874 + pinmux + vaud18
│   ├── 0020-mt6785-xiaomi-begonia-ir-tx.dtsi        # IR Blaster pwm-ir-tx (GPIO 26 / PWM_0)
│   └── 0021-power-supply-mt6359-fgadc-invert-current-polarity.patch  # Fix current_now sign (upower)
├── configs/                          # Verified host config snippets
│   ├── modprobe.d/                   # enable_hw=1 and always_on=1
│   ├── systemd/mediatek-wifi.service.d/10-bt.conf   # Correct Wi-Fi -> BT boot order
│   ├── udev/99-lirc.rules            # 0660 root:plugdev on /dev/lirc0
│   └── xdg-desktop-portal/portals.conf              # GNOME FileChooser for GTK/Flatpak apps
├── docs/
│   ├── HANDOFF-COMPLETO.md           # Deep technical reference (PT-BR)
│   ├── HANDOFF-COMPLETE.en.md        # Deep technical reference (EN)
│   ├── MOBILE-UX-E-APPS.md           # Mobile audit, libadwaita apps, back gesture (PT-BR)
│   ├── MOBILE-UX-AND-APPS.en.md      # Mobile audit, libadwaita apps, back gesture (EN)
│   ├── PESQUISA-DRIVERS-BEGONIA.md   # Driver research & updated status
│   └── ORIGINAL-README.es.md         # Original fork README (historical CI/Tianma reference)
└── .github/workflows/                # GitHub Actions workflows (full image, drivers, DTB)
```

---

## Fast Local Cross-Compile (~15 seconds)

Instead of waiting on slow cloud rebuilds, compile any out-of-tree module locally inside `pmbootstrap`'s `chroot_native` (with `linux-6.16.4` prepared in `/tmp/ksrc` and `aarch64-alpine-linux-musl-gcc`):

```bash
CHROOT=~/.local/var/pmbootstrap/chroot_native
DRV=mt6359-begonia   # or audio-mt6785 / tfa9874-begonia

sudo mkdir -p "$CHROOT/tmp/$DRV"
sudo cp -r "$DRV"/* "$CHROOT/tmp/$DRV/"
sudo chroot "$CHROOT" /bin/sh -c "
  set -e
  cd /tmp/$DRV
  make -C /tmp/ksrc M=/tmp/$DRV ARCH=arm64 CROSS_COMPILE=aarch64-alpine-linux-musl- KBUILD_MODPOST_WARN=1 modules
  zstd -f -19 *.ko
"
```

> **Required vermagic:** `6.16.4 SMP preempt mod_unload aarch64` (clear `CONFIG_LOCALVERSION` and disable `CONFIG_LOCALVERSION_AUTO` before `modules_prepare`).

Via **GitHub Actions**:
- `.github/workflows/build-begonia-drivers.yaml` — builds `fp_wakeup`, `tfa9874_begonia`, `mt6785_afe_begonia`, `mt6359_begonia`, and `mt6359`.
- `.github/workflows/build-begonia-dtb.yaml` — builds `mt6785-xiaomi-begonia.dtb` with battery (`0004`) + audio (`0019`) + IR (`0020`).
- `.github/workflows/build-bt-module.yaml` — builds `bt_mtk_wmt.ko`.
- `.github/workflows/build-wifi.yaml` — builds full pmOS `6.16.4` image with internal Wi-Fi + Plasma Mobile.

---

## Safe Flash & Rollback

> **Golden rule:** **ALWAYS** back up `/dev/sdc34` (`boot`) before modifying the DTB.

```bash
# Back up on the phone (and copy off to PC!)
sudo dd if=/dev/sdc34 of=/home/user/boot-backup.img bs=1M status=progress

# In fastboot (flash or rollback):
fastboot flash boot boot.img
fastboot flash vbmeta vbmeta.img   # AVB flags=2 required (flags=0 bootloops!)
fastboot reboot
```

Install modules & host configs:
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

## Detailed Documentation

- **[AGENTS.md](AGENTS.md)** — executive summary, golden rules, and next steps for any AI agent.
- **[docs/HANDOFF-COMPLETE.en.md](docs/HANDOFF-COMPLETE.en.md)** — every hardware discovery, bug fix, exact register sequence, and how to extract `tfa98xx.cnt` / `audio_device.xml` from `/dev/sdc39`.
- **[docs/MOBILE-UX-AND-APPS.en.md](docs/MOBILE-UX-AND-APPS.en.md)** — mobile/touch audit, `GTK4`/`libadwaita` app swaps, smart animated Android back gesture (`KEY_ESC` vs `KEY_BACK`), `xdg-document-portal` fix, and virtual keyboard.
- **[docs/PESQUISA-DRIVERS-BEGONIA.md](docs/PESQUISA-DRIVERS-BEGONIA.md)** — peripheral feasibility survey (PT-BR).
- **[docs/ORIGINAL-README.es.md](docs/ORIGINAL-README.es.md)** — original Wi-Fi/Tianma build notes, Tailscale, and Kconfig/APKBUILD traps (ES).

---

## Credits, Authorship & Provenance

### 100% Original Work (`@PedrinSEP` + Antigravity agents)
- **Zero-blob 4/4 native audio drivers:** `mt6785_afe_begonia`, `mt6785_afe_begonia_mic`, `tfa9874_begonia`, `mt6359_begonia` (automated `tfa98xx.cnt` register init, stereo `VUL12` dual-mic, 3.5mm jack + `ACCDET`, earpiece).
- **Connectivity, IR, Sensors & Userspace:** `bt_mtk_wmt`, `38 kHz` IR Blaster DTB (`0020`), `91-begonia-als.rules` (`tsl2591`/`stk3310`), `cheip-usb-begonia` (safe FunctionFS MTP preserving USB networking), `cheip-ir`, **Skia Ganesh GLES + AFBC (`cortex-a55`)** CI workflow, Waydroid Android 13 + **Magisk v31.1** overlay + `revanced-gms-stub` (3 KB) + Cheip OS compositor/touch fixes.

### Upstream Base & Selectively Integrated Patches (Full Attribution)
- **minorum:** Wi-Fi/connsys forward-port (`begonia-conn-wifi` @ `3a1ea769`, `mt6785-mainline/linux` MR !2 and `mt6785-mainline/firmware` MR !1).
- **Dinolek / postmarketOS:** pmOS/Tianma workflow base (`begonia-pmos-tianma` and MR !8852).
- **Artur ([`@darkonline`](https://github.com/darkonline), Telegram `@x0cooper` / Kreata Media):** author and maintainer of **[`darkonline/nura-xiaomi-begonia`](https://github.com/darkonline/nura-xiaomi-begonia)** (and author of Cheip OS [Issue #220](https://github.com/cheipstudio-cmyk/cheip-os/issues/220)), from which selected Deep Sleep SPM, camera + `libcamera` SoftISP, `fpcd`/`libfprint` `FPC1511`, and `mtk_battery` fuel-gauge patches were selectively integrated under **`nura-port/`** (credited from initial commit `83df9b6` with strict `GPL-2.0-only` / `MIT` / `LGPL-2.1-or-later` license separation).
- **[`@vicentolabs`](https://github.com/vicentolabs):** author of the separate, parallel Cheip OS port in [`cheipstudio-cmyk/cheip-os#478`](https://github.com/cheipstudio-cmyk/cheip-os/pull/478) (referenced for full transparency; **`0` lines of code** from `#478` were used in this repository or in our PR `#481`).

## Repository Maintenance Rule

Every change tested and verified working on real hardware must be committed, documented (PT-BR + EN), and pushed to this repository.
