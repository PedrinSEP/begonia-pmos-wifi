# Status das Câmeras — `xiaomi-begonia` (Kernel `6.16.4`)

> **Idioma:** **Português** | [English](CAMERA-STATUS.en.md)

## Resumo Honesto

As câmeras do Redmi Note 8 Pro **ainda não capturam imagem** no mainline `6.16.4` — porém já mapeamos exatamente o que existe e o que falta.

### Sensores e endereços I2C (confirmados do DTBO stock `/dev/sdc36`)
| Câmera | Sensor | Nó DTBO / I2C | Status no `6.16.4` |
|---|---|---|---|
| Traseira principal (64 MP) | `s5kgw1` (Samsung) | `camera_main@1a`, AF `@0c`, EEPROM `@50` (`fragment@21`) | ❌ Sem driver V4L2 mainline |
| Ultrawide (8 MP) | `ov8856` (OmniVision) | `camera_main_two@10`, AF `@0c`, EEPROM `@50` (`fragment@26`) | 🟡 `ov8856.ko.zst` compilado e carregado! |
| Macro / Profundidade (2 MP) | `ov02a10` / `gc2375` | — | 🟡 `ov02a10.ko.zst` compilado e carregado! |
| Frontal (20 MP) | `s5k3t2` / `s5k3t1` | `camera_sub@2d`, EEPROM `@52` (`fragment@23`) | ❌ Sem driver V4L2 mainline |
| PMIC LDO de câmera | — | `subpmic_ldo@64` | ⏳ Barramentos `i2c@11008000..1101b000` `disabled` no DT atual |

### Caminho mais realista para fazer uma câmera funcionar (ex.: ler QR Code)
Verificado no código-fonte `6.16.4`: **não existe** `mtk_seninf`, `camsys` nem `camsv` dentro de `drivers/media/platform/mediatek/`.
Para evitar o port gigantesco do ISP completo (`imgsys`):
1. Portar apenas **`seninf` (CSI-2 receiver) + `camsv` (RAW DMA -> `/dev/video0`)** de `MT8183`/downstream.
2. Mirar primeiro no **`ov8856` (`0x10`)**, cujo driver V4L2 já está compilado e carregado.
3. Habilitar o barramento I2C correspondente + `subpmic_ldo@64` + MCLK/resets no DT a partir do DTBO stock.
4. Usar `libcamera` software ISP (`Simple` pipeline) ou decodificação direta para QR Code (`zbar`).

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
