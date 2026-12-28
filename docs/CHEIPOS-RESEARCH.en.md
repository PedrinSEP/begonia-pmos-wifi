# Research: Cheip OS (`cheipstudio-cmyk/cheip-os`)

> **Language:** [Português](CHEIPOS-RESEARCH.md) | **English**

## What It Is

**[Cheip OS](https://github.com/cheipstudio-cmyk/cheip-os)** ([site / web flasher](https://cheipstudio-cmyk.github.io/cheip-os/)) is an open-source mobile OS built to revive older/abandoned phones (even **1 GB RAM** devices) using:

- **Base:** **Mainline Linux + postmarketOS** (the exact same foundation as our `xiaomi-begonia` port!).
- **UI (`cheip-shell`):** custom shell and native apps written in **Rust** with **Slint**, rendered directly on the GPU via **DRM/KMS** (ultra-lightweight, no Plasma/GNOME overhead).
- **Unified App Store (3 shelves):**
  1. Native **Rust** system apps.
  2. **Linux / Alpine** apps (e.g., Tuba, Dialect, Console).
  3. **Android apps via Waydroid** (e.g., Aurora Store, F-Droid, VLC, NewPipe).
- **Modular porting:** keeps per-device configs, drivers, and patches isolated under **`devices/<codename>/`**, sharing shell, store, and OTA updates across devices.
- **Web flasher:** browser-based installer (Chrome/Edge) guiding users through flashing.

## Why It Fits `xiaomi-begonia` So Well

| Aspect | Typical 1 GB RAM target | Our `xiaomi-begonia` (MT6785) |
|---|---|---|
| Base | Mainline + postmarketOS | **Mainline `6.16.4` + postmarketOS** ✅ |
| RAM | 1 GB (tight for Waydroid) | **6 GB LPDDR4X** (plenty of headroom for Waydroid!) 🚀 |
| Audio | Often partial/WIP | **4/4 verified** (`TFA9874`, 3.5mm + ACCDET, earpiece, **stereo dual mics `VUL12`**!) ✅ |
| Connectivity | Varies by port | **Wi-Fi + BT 5.0 + IR Blaster** verified ✅ |
| UI independence | `devices/<codename>/` | Our kernel/driver layer is **100% UI-agnostic**! |

## Recommended Next Experiments (when revisiting UI)

1. Inspect **`cheip-shell`** (Rust/Slint DRM/KMS) and test running it on top of our `6.16.4` kernel alongside or replacing Plasma Mobile.
2. Evaluate **Waydroid** on `6 GB RAM` + `Mali-G76` (`Panfrost`) — check `binder`/`ashmem` kernel config options first.
3. Evaluate Cheip OS's **`devices/xiaomi-begonia/`** layout (and/or adopting its unified store & web-flasher ideas inside our repo).
4. Benchmark `cheip-shell` vs `plasma-mobile` after completing thermal (`lvts`) and camera (`seninf` + `camsv` + `ov8856`) bring-up.
