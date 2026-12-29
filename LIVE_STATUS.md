# Live Hardware & Stack Status — Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785)

Kernel: **`6.16.4 #1 SMP PREEMPT`** (GitHub Actions run `52408188353`, commit `632fccc`)  
Shell: **`Cheip OS` (`feat/begonia-shell` @ `d5d7e7a`, Skia Ganesh GLES + AFBC, `cortex-a55`)**  
Android: **Waydroid Android 13 + Magisk v31.1 (`31100`)**

> Credits: Selective kernel/camera/fingerprint/deepsleep patches ported from **Artur (`@darkonline`, Telegram `@x0cooper` / Kreata Media — [`darkonline/nura-xiaomi-begonia`](https://github.com/darkonline/nura-xiaomi-begonia), Cheip OS [Issue #220](https://github.com/cheipstudio-cmyk/cheip-os/issues/220))** with strict license separation (`GPL-2.0-only` kernel/patches, `MIT` userspace tools, `LGPL-2.1-or-later AND GPL-2.0-or-later` libcamera), alongside prior Cheip OS `xiaomi-begonia` integration work by **[`@vicentolabs`](https://github.com/vicentolabs)** ([PR #478](https://github.com/cheipstudio-cmyk/cheip-os/pull/478)). Zero proprietary blobs or credentials committed.

## Verified Live on Device (`boot-final-abc-v5.img`, `0` failed systemd system & user units)

| Subsystem | Status | Live Evidence |
| --- | --- | --- |
| **Display & UI** | ✅ Live | `cheip-shell` `linuxkms-skia-opengl` (`d5d7e7a`), `1080×2340`, AFBC on, `fps: dynamic 30/60`, FemtoVG rollbacks removed (+177 MB), `plasma-xdg-desktop-portal-kde.service` masked (0 core dumps) |
| **Input / Touch** | ✅ Fixed | Stripped duplicate `evdev.ko.zst` & `usb-storage.ko.zst` from ramdisk (`boot-final-abc-v2.img`); 1 `/dev/input/event*` per device; `ToWl::TouchFrame` + `release_all_touches()` |
| **Wi-Fi + IPv6** | ✅ Live | `wlan0` UP (`192.168.3.105/24`) + IPv6 (`CONFIG_SHADOW_CALL_STACK=y`, `CONFIG_CFG80211_WEXT=y`) |
| **Bluetooth** | ✅ Live | `hci0` `00:00:46:76:63:01`, `Powered: yes`, paired devices preserved |
| **Battery / Fuel Gauge** | ✅ Live | `mtk-battery-manager` + `mt6359_battery`: real voltage (`4.14–4.29V`), real SOC (`51–93%`), real temp (`37–38°C`), `4466 mAh` |
| **Audio 4/4 (zero-blob)** | ✅ Live | `tfa9874_begonia`, `mt6359_begonia`, `mt6785_afe_begonia*`, `mt6359-accdet`; Android `STREAM_MUSIC=15/15` |
| **IR Blaster** | ✅ Live | `/dev/lirc0` (`0020-mt6785-xiaomi-begonia-ir-tx.dtsi`, 38 kHz) |
| **LVTS Thermal & GPU** | ✅ Live | Real LVTS temps; GPU capped `270–806 MHz` (`0066`) |
| **CPUIdle & Deep Sleep** | ✅ Live | `WFI` + `cpu-off`; `s2idle [deep]`; `mt6785-spm: firmware status 1, running` |
| **Fingerprint `FPC1511`** | ✅ Live | `spi0.0` → `/dev/spidev0.0` (`bufsiz=262144`), `begonia-fpcd.service` `READY=1`, `libfprint-1.94.9` (`begonia_fpc`), `fprintd-list user` sees `FPC1511 (Redmi Note 8 Pro)` |
| **Rear Cameras (3/3)** | ✅ Live | `s5kgw1` (64 MP + `dw9800` AF, **`30.86 fps`**), `ov8856` (8 MP ultra-wide, **`30.33 fps`**), `gc5035` (2 MP depth on `i2c7`, **`32.12 fps`**), `Mali-G76` GPU SoftISP (**`13.1 ms/frame`** debayer), **`rotation = <90>`**, preview cap `1280×960` removed in `d5d7e7a` |
| **Sensors & Auto-Brightness** | ✅ Live | `bmi120` (`iio:device5`), `tsl2591` (**`173.7 lux`** via `91-begonia-als.rules`), `stk3310` proximity-only |
| **Zram & nftables** | ✅ Live | `/dev/zram0` (`8 GB` swap), `nftables` active, `2.9 GB` RAM free after stress test |
| **Waydroid Android 13** | ✅ Live | `stp`/`bridge`/`br_netfilter`/`ip_tables`/`xt_MASQUERADE` synced; **Magisk v31.1 (`31100`)** root via `/var/lib/waydroid/overlay/` + `Open Magisk` button; **`revanced-gms-stub` (3 KB)** for Orion Store; `qemu.hw.mainkeys=1`; `show_ime_with_hard_keyboard=1`; `private_dns_mode=off`; `media_rw` (`gid 1023`) shared folders; 0 FATAL / 0 ANR / 0 force-stops |
| **Browser (`cheip-web`)** | ✅ Updated | Default home & search switched from DuckDuckGo to Google (backup at `/usr/bin/cheip-web.ddg.bak`) |

## Deep Audit & Active Roadmap (toward 10/10)
1. **Cheip OS Compositor / Waydroid multi-window / 2-FPS Linux apps deep audit** *(4 parallel Level-1 + recursive Level-2 agents currently analyzing line-by-line)*.
2. **Camera capture `SIGABRT` & quality:** rebuild `libgstlibcamera.so` from patched `libcamera 0.8.0` tree + drain `queuedRequests_` in `SimplePipelineHandler::stopDevice()`.
3. **Front (`s5k3t1` 20 MP) & Macro (`gc2375` 2 MP) (`i2c4` `-ENXIO`):** resolve exact `FUNC_SCL4`/`FUNC_SDA4` macros from `mt6785-pinfunc.h` and add `i2c4_pins` (`bias-pull-up;`).
4. **Fingerprint `FPC1511` UI/Wake:** wire `fprintd` enroll & unlock into Cheip OS lock screen / Settings.
5. **Deep Sleep real unplugged draw test:** `rtcwake -m mem -s 15` off USB cable.
6. **Phase D extras (`nura-port/phase-d-extras/`):** VPU (`0119`) → VCODEC (`0100–0102`) → GPS LNA (standalone `.dtsi`) → Modem 4G (`0049`+standalone) → safe SMB1351 (`<= 4.33V` max cap only).
