# Pesquisa: Cheip OS (`cheipstudio-cmyk/cheip-os`)

> **Idioma:** **Português** | [English](CHEIPOS-RESEARCH.en.md)

## O que é

O **[Cheip OS](https://github.com/cheipstudio-cmyk/cheip-os)** ([site/flasher web](https://cheipstudio-cmyk.github.io/cheip-os/)) é um sistema operacional mobile open-source focado em reviver celulares antigos/abandonados (inclusive com **1 GB de RAM**) usando:

- **Base:** **Linux mainline + postmarketOS** (a mesma base que já usamos no `xiaomi-begonia`!).
- **Interface (`cheip-shell`):** shell e apps nativos escritos em **Rust** com **Slint**, renderizados diretamente na GPU via **DRM/KMS** (ultra-leve, sem peso do Plasma/GNOME).
- **Loja unificada (3 categorias):**
  1. Apps nativos em **Rust** do próprio sistema.
  2. Apps **Linux / Alpine** (ex.: Tuba, Dialect, Console).
  3. Apps **Android via Waydroid** (ex.: Aurora Store, F-Droid, VLC, NewPipe).
- **Portabilidade modular:** isola configs, drivers e patches de cada aparelho em **`devices/<codename>/`**, mantendo shell, loja e atualizações OTA compartilhados entre todos os aparelhos suportados.
- **Flasher web:** instalador via navegador (Chrome/Edge) que guia o usuário passo a passo no desbloqueio e gravação.

## Por que encaixa absurdamente bem no nosso `xiaomi-begonia`

| Ponto | Aparelhos 1 GB RAM (alvo típico do Cheip OS) | Nosso `xiaomi-begonia` (MT6785) |
|---|---|---|
| Base Linux | Mainline + postmarketOS | **Mainline `6.16.4` + postmarketOS** ✅ |
| RAM | 1 GB (Waydroid aperta!) | **6 GB LPDDR4X** (Waydroid sobra!) 🚀 |
| Áudio | Muitas vezes incompleto | **4/4 validados** (`TFA9874`, P2 + ACCDET, earpiece, **mics estéreo duplos `VUL12`**!) ✅ |
| Conectividade | Varia por aparelho | **Wi-Fi + BT 5.0 + IR Blaster** validados ✅ |
| Encaixe de arquitetura | `devices/<codename>/` | Nossa camada de kernel/módulos é **100% independente de UI**! |

## Próximos experimentos recomendados (quando retomarmos UI)

1. Inspecionar o código de **`cheip-shell`** (Rust/Slint DRM/KMS) e testar se ele roda em paralelo ou no lugar do Plasma Mobile em cima do nosso `6.16.4`.
2. Testar **Waydroid** com `6 GB` de RAM + `Mali-G76` (`Panfrost`) — cuidado para verificar `binder`/`ashmem` no `kernel.config`.
3. Avaliar o formato **`devices/xiaomi-begonia/`** do Cheip OS (ou integrar nossas melhorias de áudio/BT/IR em um port oficial) — **ou** aproveitar o conceito de loja unificada + instalador web no nosso próprio repositório!
4. Só comparar o consumo de RAM e fluidez (`cheip-shell` vs `plasma-mobile`) depois de fechar térmico (`lvts`) e câmera (`seninf` + `camsv` + `ov8856`).
