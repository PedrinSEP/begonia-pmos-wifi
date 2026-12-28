# Complete Technical Handoff — `xiaomi-begonia` (postmarketOS `6.16.4`)

> **Language:** [Português](HANDOFF-COMPLETO.md) | **English**

This document collects **every hardware discovery, verified fix, encountered bug, and build/flash/rollback procedure** so any developer or AI agent can pick up the project exactly where we left off.

---

## 1. Environment & Partitions

- **Device:** Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MediaTek MT6785)
- **OS:** postmarketOS edge, KDE Plasma Mobile, Wayland (`WAYLAND_DISPLAY=wayland-1`)
- **Kernel:** `6.16.4 #3-postmarketos-mediatek-mt6785 SMP PREEMPT aarch64` (`minorum/linux` @ `3a1ea7694219eb2fd513f0e630f2a882eab5c86f`)
- **Required vermagic:** `6.16.4 SMP preempt mod_unload aarch64`
- **SSH access:**
  - Wi-Fi: `user@192.168.3.105` (passwordless SSH key)
  - USB NCM: `10.42.0.1` (NM tether) or `172.16.42.1`
- **Relevant partitions:**
  - `/dev/sdc34` — `boot` (64 MB, kernel + ramdisk + DTB)
  - `/dev/sdc36` — stock `dtbo` (4 MB, factory source of truth for pins/IRQs)
  - `/dev/sdc39` — stock `vendor` (read-only, holds `/vendor/firmware/tfa98xx.cnt` and `/vendor/etc/audio_device.xml`)

### Mandatory backups (kept outside Git, on PC and phone)
- `boot-backup-pre-audio-dtb.img` (64 MB) — pre-audio DTB
- `boot-backup-pre-ir-dtb.img` (64 MB) — working audio DTB, pre-IR Blaster

---

## 2. How the Drivers Work (and Critical Discoveries)

### 2.1 Speaker Audio (`mt6785_afe_begonia` + `tfa9874_begonia`) — ✅ Verified live

**Why audio was initially silent even with DMA running (and how each issue was fixed):**
1. **`request_irq(298): -22` and 100k IRQ storm:**
   - Cause: `map_afe_irq()` targeted `arm,gic-v3` directly, which rejects `IRQ_TYPE_LEVEL_LOW` or storms on `LEVEL_HIGH`.
   - Fix: use **`of_find_compatible_node(NULL, NULL, "mediatek,mt6785-sysirq")`** with `IRQ_TYPE_LEVEL_LOW` -> yields **`MT_SYSIRQ 184 Level mt6785-afe`** (`irq_hits=23..58`, `poll_hits=0`).
2. **Missing `APLL2` clock tree + wrong divider (`div3` rounded to `17`):**
   - Fix: enable full chain `apll2` (`196608001 Hz`) -> `top_audio2` -> `top_audio_eng2` (`apll2_d8 = 24576000 Hz`) -> `top_apll_i2s3` -> `top_apll12_div3` (`12288001 Hz`, **requesting `12289000` Hz so CCF rounds to divider `16`**) + `aud_24m`, `aud_apll2_tuner`, `aud_dac_predis`, `aud_conn_i2s`.
3. **`HD_EN = 1` prevented `TFA9874` from locking onto I2S3:**
   - Fix: clear `BIT(12)` (`HD_EN = 0`) in `AFE_I2S_CON3` -> `0x00020a0b` for `S32_LE`, and set `AFE_CONN_24BIT` (`0x006c`) `|= 0x3`.
4. **Deadlock/reboot when stopping `speaker-test`:**
   - Cause: `hrtimer_cancel()` called inside `spin_lock_irqsave()`.
   - Fix: use `hrtimer_try_to_cancel()` under the lock and `hrtimer_cancel()` only in `mt6785_pcm_close()`.
5. **`TFA9874` muted even with valid I2S3:**
   - Discovery: `/vendor/firmware/tfa98xx.cnt` (646 B, from `/dev/sdc39`) uses **`9874_dummy.patch`** — **no proprietary DSP blob is needed!**
   - Fix: apply the exact decoded factory bitfield sequence from `tfa98xx.cnt` + `speaker` profile (`REV=0x0c74`, `0x20=0x2890`, `0x23=0x0019`, `0x02=0x22c8`, etc.) with `always_on = true` and a 1s `keepalive_work` keeping **`0x00=0x0018` (`AMPE|DCA`, `PWDN=0`)** and **`0x01=0x0004` (`MANSCONF=1`)** even across cold reboots.

Persistence:
- `/etc/modprobe.d/mt6785-afe.conf`: `options mt6785_afe_begonia enable_hw=1`
- `/etc/modprobe.d/tfa9874.conf`: `options tfa9874_begonia always_on=1`

### 2.2 3.5mm Headphone Jack (`HPL`/`HPR`) & Earpiece (`RCV`) (`mt6359_begonia`) — 🧪 Registers OK

- Source: [mt6359-begonia/mt6359_begonia.c](../mt6359-begonia/mt6359_begonia.c).
- Grabs `regmap` from parent `1000d000.pwrap:pmic` (`struct mt6397_chip`).
- Runs the exact mainline `sound/soc/codecs/mt6359.c` sequences (`SUPPLY_SEQ_*`, `hp_main_output_ramp`, `hp_aux_fb_ramp`, `hp_pull_down`, `hp_vol_ramp`, `mt_rcv_event`, `SGEN`).
- Runtime switch via `/sys/module/mt6359_begonia/parameters/mode`:
  - `off` (safe default), `hp` (3.5mm jack), `rcv` (earpiece), `hp_sgen` / `rcv_sgen` (MT6359 internal sine generator).
- Verified on real PMIC without affecting `TFA9874`:
  - `mode=hp`: `DEC_CON0=0x3aff`, `DEC_CON1=0x7703`, `DEC_CON13=0x0001`, `DEC_CON14=0x0015`, `ZCD_CON2=0x0408` (`0 dB`).
  - `mode=rcv`: `DEC_CON0=0x0009`, `DEC_CON6=0x009b`, `DEC_CON13=0x0001`, `DEC_CON14=0x0015`, `ZCD_CON3=0x0008` (`0 dB`).
  - `mode=off`: cleanly powers down (`DEC_CON0=0x0000`, `DEC_CON13=0x0010`, `DEC_CON14=0x0000`).
- **Microphone routing (from `/vendor/etc/audio_device.xml`, for upcoming `UL1` capture):**
  - `builtin_Mic_Mic1`: `MISO0_MUX=UL1_CH1`, `MISO1_MUX=UL1_CH1`, `ADC_L_Mux=Left Preamplifier`, `PGA_L_Mux=AIN0`.
  - `builtin_Mic_Mic2`: `MISO0_MUX=UL1_CH2`, `MISO1_MUX=UL1_CH2`, `ADC_R_Mux=Right Preamplifier`, `PGA_R_Mux=AIN2`.

### 2.3 IR Blaster (`pwm-ir-tx`) — ✅ Verified on real silicon

- Confirmed directly from stock DTBO (`/dev/sdc36`): **`GPIO 26`, `FUNC 1` (`PWM_0`) = `pwm0@11006000` channel 0**.
- Patch: [patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi](../patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi).
- When editing the DTB directly with `dtc`, **only** `/ir-tx`, `/soc/pinctrl@10005000/irtx-pins` (`phandle = 0x88`) were added and `/soc/pwm@11006000` (`phandle = 0x89`) enabled — **zero existing phandles shifted**.
- Post-reboot: `pwm_mediatek`, `pwm_ir_tx`, and `rc_core` auto-load; `/dev/lirc0` (`root:plugdev 0660` via `configs/udev/99-lirc.rules`); hardware `GPIO MODE3` (`0x10005330`) = `0x00111110` (`GPIO26 = mode 1`); `38 kHz / 33% duty` test burst wrote `28 bytes` cleanly.

### 2.4 Wi-Fi + Bluetooth 5.0 (Boot Order) — ✅ Verified on cold reboot

- **Previous issue:** loading `bt_mtk_wmt` from `/etc/modules-load.d/` raced with `wmt_drv`/`mediatek-wifi.service` (`func(3) pwr_on fail(-3)` and `No default controller available`).
- **Fix:** removed `/etc/modules-load.d/bt-mtk-wmt.conf` and added [configs/systemd/mediatek-wifi.service.d/10-bt.conf](../configs/systemd/mediatek-wifi.service.d/10-bt.conf), reloading `bt_mtk_wmt`, running `rfkill unblock bluetooth`, and restarting `bluetooth.service` after Wi-Fi is up.
- **Result:** on cold reboot, `wlan0` (`192.168.3.105`) and `hci0` (`00:00:46:76:63:01`, `Powered: yes`) come up cleanly on their own.

### 2.5 Fingerprint (`fp_wakeup`) — ❌ Does not work without TEE

- Stock DTBO confirms `goodix,goodix-fp` on `spi0`, `fpc,gpio_irq = 4`.
- `IRQ 31` (`mt-eint 4 Edge`, `gpio-516`) stayed at `0` interrupts even with `pulse_reset=1`; `gpio-516` stuck `hi`; `vfp` (`MT6360 LDO1`) `disabled` (`1.8V`, 0 consumers).
- Reason: capacitive FP sensors require SPI initialization via proprietary TEE (`Trustonic`/`Beanpod`) to arm touch IRQs.
- Module unloaded and **not** persisted.

### 2.6 Antigravity CLI (`begonia-pmos`) Autostart — ✅ Fixed

- Enabled `sudo loginctl enable-linger user`.
- **Gotcha:** `agy remote-control start` **deletes any systemd unit named `agy-remote-control.service`!**
- Fix: created **`~/.config/systemd/user/begonia-agy-rc.service`** (`Type=simple`, `KillMode=process`, `Restart=always`, `RestartSec=10`) running `~/.local/bin/agy-rc-supervisor.sh`, which ensures `agy-box` is running, waits for DNS (`daily-cloudcode-pa.googleapis.com`), and uses `GODEBUG=netdns=cgo`.

---

## 3. Extracting Reference Files from Stock `vendor` (Read-Only)

If you need `tfa98xx.cnt` or `audio_device.xml` (not committed here as they are proprietary vendor files):
```bash
# On the phone (read-only!):
sudo mkdir -p /tmp/vendor-ro
sudo mount -o ro /dev/sdc39 /tmp/vendor-ro
cp /tmp/vendor-ro/firmware/tfa98xx.cnt ~/
cp /tmp/vendor-ro/etc/audio_device.xml ~/
sudo umount /tmp/vendor-ro
```

---

## 4. Setting Up Fast Local Cross-Compile (~15s)

1. Ensure `pmbootstrap`'s `chroot_native` exists at `~/.local/var/pmbootstrap/chroot_native` (with `aarch64-alpine-linux-musl-gcc`, `make`, `dtc`, `zstd`).
2. Extract kernel `6.16.4` (`minorum/linux` @ `3a1ea7694219eb2fd513f0e630f2a882eab5c86f`) to `$CHROOT/tmp/ksrc`, copy `bt-mtk-wmt/kernel.config`, clear `CONFIG_LOCALVERSION` / disable `CONFIG_LOCALVERSION_AUTO`, and run `make ARCH=arm64 modules_prepare`.
3. Build any module with `KBUILD_MODPOST_WARN=1` (see [README.en.md](../README.en.md)).
4. Copy `*.ko.zst` to `/lib/modules/6.16.4/extra/` on the phone and run `sudo depmod -a`.

---

## 5. Known Limitations & Next Work

- **`upower` / battery:** `mt6360-chg` reports `Charging`, while `mt6359-fgadc` reports negative `current_now` (`-808716` uA), causing the UI indicator to show discharging.
- **Thermal:** no `thermal_zone*` currently loaded (`CONFIG_MTK_LVTS_THERMAL=m`, `CONFIG_MTK_THERMAL=m`).
- **Microphones / ACCDET:** next step after physical `mt6359_begonia` listening test.
- **Packaging:** eventually build two reproducible zips (**fastboot** and **TWRP**).
- **Future research — CheipOS:** study the **CheipOS** project in detail (~15 min video): ~1 GB RAM footprint, custom mobile UI, and **Waydroid** integration for Android apps. Evaluate both porting ideas/features into our setup and running CheipOS userspace/UI on top of our verified `xiaomi-begonia` kernel/drivers (audio, BT, Wi-Fi, IR, etc. are UI-agnostic). Pause further Plasma Mobile UI polish until after this evaluation.
- **Security:** revoke any old GitHub token and use an SSH key or minimal-scope fine-grained PAT.
