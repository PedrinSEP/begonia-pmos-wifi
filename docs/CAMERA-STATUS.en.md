# Camera Status — `xiaomi-begonia` (Kernel `6.16.4`)

> **Language:** [Português](CAMERA-STATUS.md) | **English**

## Honest Summary

The Redmi Note 8 Pro cameras **cannot capture images yet** on mainline `6.16.4`, but we have mapped exactly what exists and what is missing.

### Sensors & I2C Addresses (confirmed from stock DTBO `/dev/sdc36`)
| Camera | Sensor | DTBO Node / I2C | Status on `6.16.4` |
|---|---|---|---|
| Rear Main (64 MP) | `s5kgw1` (Samsung) | `i2c2`: `camera_main@1a`, AF `@0c`, EEPROM `@50` (`fragment@21`) | ❌ No mainline V4L2 driver |
| Ultrawide (8 MP) | `ov8856` (OmniVision) | `i2c7`: `camera_main_two@10`, AF `@0c`, EEPROM `@50` (`fragment@26`) | 🟡 `ov8856.ko.zst` compiled & loaded! |
| Macro / Depth (2 MP) | `ov02a10` / `gc2375` | — | 🟡 `ov02a10.ko.zst` compiled & loaded! |
| Front (20 MP) | `s5k3t2` / `s5k3t1` | `i2c4`: `camera_sub@2d`, EEPROM `@52`, `camera_sub_two@2e` (`fragment@23`) | ❌ No mainline V4L2 driver |
| Camera LDO PMIC | — | `subpmic_ldo@64`, `mt_pmic_vcamio_ldo_reg`, `mt_pmic_vtp_ldo_reg` | ⏳ Buses `i2c@11008000..1101b000` are `disabled` in current DT |

### Confirmed Downstream Sources (HTTP 200)
- `xiaomi-begonia-dev/android_kernel_xiaomi_mt6785` (`drivers/misc/mediatek/imgsensor/src/mt6785`, `seninf`, `camsv`/`camsys`).
- Stock DTBO (`/dev/sdc36`, FDT #0 at offset 64, 88205 B) holds every `cam0_rst0/1..cam4_pnd0/1`, `cam0_ldo_vcama/vcamd`, `cam0_mclk_*`, and `cam_mipi_switch_sel_0/1` state.

### Most Realistic Path to a Working Camera (e.g. QR Codes)
Verified in the `6.16.4` tree: **no** `mtk_seninf`, `camsys`, or `camsv` exists under `drivers/media/platform/mediatek/`.
To avoid porting the entire ISP (`imgsys`):
1. Port only **`seninf` (CSI-2 receiver) + `camsv` (RAW DMA -> `/dev/video0`)** from `MT8183`/downstream.
2. Target **`ov8856` (`0x10`)** first (its V4L2 driver is already compiled & loaded).
3. Enable the matching I2C bus + `subpmic_ldo@64` + MCLK/resets in DT from stock DTBO.
4. Use `libcamera` software ISP (`Simple` pipeline) or direct `zbar` QR decoding.

### The Real Blocker: SoC Pipeline (`SENINF` + `CAMSYS` + `IMGSYS`)
Even with I2C sensor drivers compiled (`ov8856.ko`, `ov02a10.ko`), **no camera app can open `/dev/video0` without the MT6785 camera controller drivers**:
- **`SENINF` (CSI-2 receiver)** — receives MIPI CSI-2 streams from sensors.
- **`CAMSYS` (`camsys@1a000000`, `larb6`)** — RAW DMA capture through IOMMU.
- **`IMGSYS` (`imgsys@15020000`, `larb5`)** — debayer/ISP (or RAW bypass for `libcamera` software ISP).
- **`V4L2` async + media controller** — links DT sensor nodes to `SENINF`/`CAMSYS`.

Clocks and LARBs **already exist in the `6.16.4` Device Tree**, but mainline MediaTek `mtk-cam` does not support MT6785 yet and requires a dedicated port (full kernel rebuild + `libcamera` / `Snapshot` / `Megapixels` pipeline).

### Ready for Future Camera Bring-Up
- `ov8856.ko.zst` and `ov02a10.ko.zst` verified for out-of-tree compilation on `6.16.4`.
- Stock DTBO (`/dev/sdc36`) holds MCLK, `reset-gpios`, `pwdn-gpios`, and I2C bus mappings for each sensor.
