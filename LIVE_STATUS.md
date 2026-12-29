# Live Hardware Status — Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785)

Kernel: **`6.16.4 #1 SMP PREEMPT`** (GitHub Actions run `52408188353`, commit `632fccc`)  
OS: **postmarketOS edge + Cheip OS (`Skia Ganesh GLES + AFBC`, `cortex-a55`) + Waydroid Android 13**

> Credits: Selective kernel/camera/fingerprint/deepsleep patches ported from **Kreata Media (`darkonline/nura-xiaomi-begonia`)** with strict license separation (`GPL-2.0-only` kernel/patches, `MIT` userspace tools, `LGPL-2.1-or-later AND GPL-2.0-or-later` libcamera). Zero proprietary blobs committed.

## Verified Live on Device (`boot-final-abc-v5.img`, `0` failed systemd units)

| Subsystem | Status | Live Evidence |
| --- | --- | --- |
| **Display & UI** | ✅ Live | `cheip-shell` `linuxkms-skia-opengl`, `1080×2340`, AFBC on, `fps: dynamic 30/60`, FemtoVG rollbacks removed (+177 MB) |
| **Input / Touch** | ✅ Fixed | Stripped duplicate `evdev.ko.zst` & `usb-storage.ko.zst` from ramdisk (`boot-final-abc-v2.img`); 1 `/dev/input/event*` per device |
| **Wi-Fi + IPv6** | ✅ Live | `wlan0` UP + IPv6 (`CONFIG_SHADOW_CALL_STACK=y`, `CONFIG_CFG80211_WEXT=y`) |
| **Bluetooth** | ✅ Live | `hci0` `00:00:46:76:63:01`, `Powered: yes`, paired devices preserved |
| **Battery / Fuel Gauge** | ✅ Live | `mtk-battery-manager` + `mt6359_battery`: real voltage (`4.14–4.29V`), real SOC (`89–93%`), real temp (`37–38°C`), `4466 mAh` |
| **Audio 4/4 (zero-blob)** | ✅ Live | `tfa9874_begonia`, `mt6359_begonia`, `mt6785_afe_begonia*`, `mt6359-accdet` |
| **IR Blaster** | ✅ Live | `/dev/lirc0` (`0020-mt6785-xiaomi-begonia-ir-tx.dtsi`, 38 kHz) |
| **LVTS Thermal & GPU** | ✅ Live | Real LVTS temps; GPU capped `270–806 MHz` (`0066`) |
| **CPUIdle & Deep Sleep** | ✅ Live | `WFI` + `cpu-off`; `s2idle [deep]`; `mt6785-spm: firmware status 1, running` |
| **Fingerprint `FPC1511`** | ✅ Live | `spi0.0` → `/dev/spidev0.0` (`bufsiz=262144`), `begonia-fpcd.service` `READY=1`, `libfprint-1.94.9` (`begonia_fpc`), `fprintd-list user` sees `FPC1511 (Redmi Note 8 Pro)` |
| **Rear Cameras (3/3)** | ✅ Live | `s5kgw1` (64 MP + `dw9800` AF, **`30.86 fps`**), `ov8856` (8 MP ultra-wide, **`30.33 fps`**), `gc5035` (2 MP depth on `i2c7`, **`32.12 fps`**), `Mali-G76` GPU SoftISP (**`13.1 ms/frame`** debayer), **`rotation = <90>`** |
| **Sensors** | ✅ Live | `bmi120` (`iio:device5`), `tsl2591` (`iio:device3`), `stk3310` (`iio:device4`) |
| **Zram & nftables** | ✅ Live | `/dev/zram0` (`8 GB` swap), `nftables` active, `modules.builtin`/`order` synced |
| **Waydroid Android 13** | ✅ Live | `stp`/`bridge`/`br_netfilter`/`ip_tables`/`xt_MASQUERADE` synced, `waydroid0` OK, `REQUEST_INSTALL_PACKAGES` granted to `com.orion.store` |
| **Browser (`cheip-web`)** | ✅ Updated | Default home & search switched from DuckDuckGo to Google (backup at `/usr/bin/cheip-web.ddg.bak`) |

## Active Follow-ups (toward 10/10)
1. **Camera crash on capture:** `FATAL pipeline_handler.cpp:398 assertion "data->queuedRequests_.empty()" failed in stop()` — being audited now; fix by draining queued requests / matching `libgstlibcamera.so` build.
2. **Camera image quality:** tune SoftISP AE/AWB/LSC/CCM and rebuild `libgstlibcamera.so` from patched tree.
3. **Front (`s5k3t1`) & Macro (`gc2375`) cameras (`i2c4` `-ENXIO`):** being investigated now.
4. **Native "Android Settings" button** inside Cheip OS Settings → Apps → Android apps (calling `waydroid app launch com.android.settings`).
5. **Phase D extras** (`nura-port/phase-d-extras/`): 4G LTE/SMS modem, GPS, SMB1351 18W fast charge, VCODEC, NPU.
6. **Commit `gc5035` (`i2c7`) + `rotation = <90>`** fix into CI workflow and verify unplugged Deep Sleep current draw.
