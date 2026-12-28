# Status das Câmeras — `xiaomi-begonia` (Kernel `6.16.4`)

> **Idioma:** **Português** | [English](CAMERA-STATUS.en.md)

## Resumo Honesto

As câmeras do Redmi Note 8 Pro **ainda não capturam imagem** no mainline `6.16.4` — porém já mapeamos exatamente o que existe e o que falta.

### Sensores do aparelho
| Câmera | Sensor | Status no `6.16.4` |
|---|---|---|
| Traseira principal (64 MP) | `s5kgw1` (Samsung) | ❌ Sem driver V4L2 mainline |
| Ultrawide (8 MP) | `ov8856` (OmniVision) | 🟡 Driver `drivers/media/i2c/ov8856.c` existe no `6.16.4` |
| Macro / Profundidade (2 MP) | `ov02a10` / `gc2375` | 🟡 Driver `drivers/media/i2c/ov02a10.c` existe no `6.16.4` |
| Frontal (20 MP) | `s5k3t2` / `s5k3t1` | ❌ Sem driver V4L2 mainline |

### O verdadeiro bloqueio: pipeline SoC (`SENINF` + `CAMSYS` + `IMGSYS`)
Mesmo compilando os drivers I2C de sensores (`ov8856.ko`, `ov02a10.ko`), **nenhum aplicativo de câmera consegue abrir `/dev/video0` sem o driver do controlador de câmera do MT6785**:
- **`SENINF` (CSI-2 receiver)** — recebe os dados MIPI CSI-2 dos sensores.
- **`CAMSYS` (`camsys@1a000000`, `larb6`)** — captura RAW em DMA/IOMMU.
- **`IMGSYS` (`imgsys@15020000`, `larb5`)** — debayer/ISP (ou bypass RAW para `libcamera` software ISP).
- **`V4L2` async + media controller** — amarra os nós de sensor no DT com `SENINF`/`CAMSYS`.

Os clocks e LARBs **já existem no Device Tree** do `6.16.4`, mas o driver MediaTek `mtk-cam` mainline ainda só cobre gerações mais novas (ex.: MT8188/MT8195/MT8365) e exige um port dedicado (kernel rebuild + pipeline `libcamera` / `Snapshot` / `Megapixels`).

### O que já está pronto para quando formos atacar câmera
- `ov8856.ko.zst` e `ov02a10.ko.zst` verificados para compilação out-of-tree no `6.16.4`.
- Referência `patches/0019` e DTBO stock (`/dev/sdc36`) disponíveis para mapear pinos de MCLK, `reset-gpios`, `pwdn-gpios` e barramentos I2C de cada sensor.
