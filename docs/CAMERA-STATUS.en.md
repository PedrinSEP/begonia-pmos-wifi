# Camera Status — `xiaomi-begonia` (Kernel `6.16.4`)

> **Language:** [Português](CAMERA-STATUS.md) | **English**

## Honest Summary

The Redmi Note 8 Pro cameras **cannot capture images yet** on mainline `6.16.4`, but we have mapped exactly what exists and what is missing.

### Device Sensors
| Camera | Sensor | Status on `6.16.4` |
|---|---|---|
| Rear Main (64 MP) | `s5kgw1` (Samsung) | ❌ No mainline V4L2 driver |
| Ultrawide (8 MP) | `ov8856` (OmniVision) | 🟡 `drivers/media/i2c/ov8856.c` exists in `6.16.4` |
| Macro / Depth (2 MP) | `ov02a10` / `gc2375` | 🟡 `drivers/media/i2c/ov02a10.c` exists in `6.16.4` |
| Front (20 MP) | `s5k3t2` / `s5k3t1` | ❌ No mainline V4L2 driver |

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
