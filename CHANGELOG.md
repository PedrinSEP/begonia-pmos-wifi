# Changelog

Todas as mudanças notáveis e verificadas em hardware real no **Redmi Note 8 Pro (`xiaomi-begonia`, kernel `6.16.4`)** serão registradas aqui.
All notable hardware-verified changes for **Redmi Note 8 Pro (`xiaomi-begonia`, kernel `6.16.4`)** are documented here.

## [2026-12-28] — Áudio Speaker, IR Blaster, MT6359 P2/RCV, Mobile UX & Docs Bilíngues

### Verificado ao vivo / Verified live (12ª rodada — **Cheip OS + Android 13 (Waydroid) rodando ao vivo no Note 8 Pro!**)
- **Cheip OS (`cheip-shell-aarch64` oficial `shell-dev`):**
  - Subiu de primeira a **60 FPS** (`117,8 MB` RAM, `FemtoVG OpenGL` no `Mali-G76 Panfrost`, `1080×2340 @ 3x = 360×780`, encaixado no notch gota d'água!).
  - **`devices/xiaomi-begonia/`** criado no clone local `~/cheip-os-study` (`device_check.py`: `ok`, `sh -n`, `visudo -cf` aprovados, com créditos GPLv3 a `cheipstudio-cmyk/cheip-os` e `sabbirbbs`/`xiaomi-beryllium`).
  - **Wi-Fi scan corrigido:** regra Polkit `50-cheip-network.rules` (14 redes encontradas na hora fora de seat `logind` ativo).
  - **Áudio PipeWire protegido:** `cheip-helper-begonia` mantém `/etc/asound.conf` intacto (no-op silencioso em `audio-route`).
- **Android 13 (`LineageOS 20.0`, `2026`) via Waydroid — 100% FUNCIONAL:**
  - `waydroid-container.service`: removida flag `-w` (incompatível com `waydroid 1.6.3`).
  - `lxc 7.0.0` + `waydroid 1.6.3`: `mnt_extra` (WSLg) / `tmp` / `var` / `run` ajustados com `nodev,create=dir,optional 0 0`.
  - `cheip-helper-begonia`: corrigido `response[-1]` (Android 10 de 2021, quebrava `APEX` e `surfaceflinger`) → **`response[0]`** (**Android 13 / LineageOS 20.0**, boot em **21 s**, `sys.boot_completed=1`, `Panfrost`).
  - **Internet no Android:** criado `52_waydroid.nft` (DHCP 67, DNS 53, `forward` em `waydroid0`) → **`192.168.240.112`**, `ping 8.8.8.8` **`13,7 ms` / `0%` perda**.
  - **Tela cheia nativa:** `persist.waydroid.multi_windows = false` e sem override de `width`/`height`/`density` → Android auto-negocia **`720×1504 @ 360 dpi`** (`SCALE=2` exato do `wl.rs`!).
  - **Consumo combinado (Cheip OS + Android 13 juntos):** **`1,9 GB / 5,3 GB` (`2,7 GB` livres!)**.
  - **Toolchain local pronto no PC:** `rustc 1.101.0` + `cargo` (`aarch64-unknown-linux-musl`) + `clang 18.1.3` + `lld` + `llvm`.

### Verificado ao vivo / Verified live (11ª rodada — Lockscreen swipe/PIN, diagnóstico `VUL12` & nota CheipOS)
- **Tela de bloqueio (`configs/plasma-mobile/FlickContainer.qml`):**
  - Causa raiz de sumir com 1 toque: no C++ do `kscreenlocker` (`KSldApp::userActivity()`), `if (isGraceTime() || !m_requirePassword) unlock();` destrava em qualquer toque quando `RequirePassword=false`.
  - Mantidos `RequirePassword=true`, `LockGrace=0` e `FlickContainer.qml` com limite estrito de **35%** no swipe (`movingUp = __oldPosition < position; if (movingUp && openFactor >= 0.35)`). `/etc/pam.d/kde` mantido no padrão nativo (sem `pam_permit.so`, que travava no fundo desfocado).
- **Microfones estéreo duplos `VUL12` (`mt6359_begonia.c` + `mt6785_afe_begonia_mic.c`) — 100% VERIFICADO AO VIVO!**
  - **Causa raiz #1 (offset errado):** `MT6359_AUDIO_DIG_CFG` estava em `0x23cc` (`AFE_ADDA_MTKAIF_RX_CFG0`, playback!) em vez de **`0x23e4`** (auditados todos os 21 registradores contra `mt6359.h`). Corrigido para `0x23e4` (readback exato **`0x0c0c`** com `mtkaif_phase=12`) + **`MICBIAS2` (`0x252a` = `0x0021`)** para o microfone superior (`AIN2`).
  - **Causa raiz #2 (ganho/DC):** com `gain=2/3 (+12/+18 dB)`, o bias DC `+6465` estourava o teto `+32407`! Ajustado padrão para **`mic_gain_l=0`, `mic_gain_r=0` (`+0 dB`)** + HPF IIR de **50 Hz** em hardware (`UL_IIR_ON_TMP_CTL`).
  - **Causa raiz #3 (trava FIFO MTKAIF):** `ADDA_AFE_ON=1` deve estar ativo antes da transição `0x23e8: 0x3800→0x3900` (`mon1=0x30300000..0x40400000`).
  - **Resultado real (10 s estéreo, `/tmp/voice10.wav`):**
    - Silêncio (`2,0–2,5 s`): **`L rms=0,7`, `R rms=1,0`** (`-93 dBFS`, `mean=-0,5`).
    - Microfone superior **`R (AIN2)`** solo (`4,5–5,0 s`): **`pk=12.396`** (`L pk=189`, **36 dB de separação!**).
    - Microfone inferior **`L (AIN0)`** solo (`5,5–6,0 s`): **`pk=8.111`** (`R pk=51`, **44 dB de separação!**).
  - **Todos os 4/4 caminhos de áudio do `xiaomi-begonia` estão 100% funcionais:** speaker (`TFA9874`), fones P2 (`HPL`/`HPR` + detecção automática `ACCDET EINT0`), earpiece (`RCV`) e microfones estéreo duplos (`AIN0` + `AIN2`).
- **Auditoria Fase 2 (somente leitura):**
  - **Térmico:** `lvts_thermal.ko.zst` em `/lib/modules/6.16.4/kernel/drivers/thermal/mediatek/` já suporta **`mediatek,mt6785-lvts`**, porém exige `nvmem-cells` (min 3), e `/sys/bus/nvmem/devices/` ainda está vazio — requer nó DT de `efuse` + `lvts`.
  - **Bateria (`patches/0021`):** **JÁ APLICADO/CORRETO no kernel `6.16.4` atual!** Verificado ao vivo em Hardware: `Charging` (`online=1, Fast, V=4.341 V`) lê **`+863037 uA`** (positivo) e `Discharging` (`online=0, V=4.162 V`) lê **`-601807 uA`** (negativo). **NÃO reaplicar `0021`**.
  - **Empacotamento:** `packaging/build-zips.sh --dry-run` validado (`fastboot` + `twrp`).
- **Persistência automática do microfone no boot / PipeWire:**
  - Adicionados `configs/modprobe.d/mt6785-afe-mic.conf`, `configs/modprobe.d/mt6359-begonia.conf`, `scripts/audio/begonia-mic-init` e `configs/systemd/begonia-mic-init.service` (`enabled` e `active`).
  - Executa automaticamente no boot a trava `ADDA_AFE_ON=1` → `mic_en 0→1`. Validado ao vivo via **`pw-record` (PipeWire)**: `n=187392 | L nz=95281 pk=256 | R nz=95182 pk=256` na primeira chamada!
- **Pesquisa Cheip OS concluída (`docs/CHEIPOS-RESEARCH.md` / `.en.md`):**
  - Mapeado **`cheipstudio-cmyk/cheip-os`**: baseado em **Linux mainline + postmarketOS** (mesma base do nosso port!), UI **`cheip-shell` em Rust + Slint via DRM/KMS** (roda em 1 GB de RAM) e loja unificada (Rust + Alpine + **Waydroid**). No `xiaomi-begonia` (**6 GB RAM** + 4/4 áudios + Wi-Fi + BT + IR validados!), Waydroid tem folga total!
- **Reboot frio (52 s) após `begonia-mic-init.service`:** **`0` unidades falhando** (sistema e usuário); `begonia-mic-init`, `begonia-jackd`, `begonia-vold`, `begonia-clipboard-bar`, `/dev/lirc0`, `wlan0` (`UP,LOWER_UP`), Bluetooth (`00:00:46:76:63:01`) e todos os módulos sobem sozinhos — e **`pw-record` gravou estéreo real logo após o boot** (`L nz=71792 pk=256 | R nz=71454 pk=256`).
- **Térmico (`patches/0022-mt6785-lvts-thermal.dtsi`) — 100% VERIFICADO NO SILÍCIO REAL!**
  - Gravado em `/dev/sdc34` (backup completo salvo antes) usando `phandles 0x8a..0x8d` (zero deslocamento de phandles existentes!).
  - **`nvmem_mtk_efuse` (`11c10000.efuse` → `nvmem0`)** leu calibração real de fábrica (`gt=60 °C`, `big0=19404`, `big1=19403`, `lit0=19377`, `gpu0=19394`).
  - **`lvts_thermal` (`1100b000`)** ativo com 3 zonas: `cpu-big0-thermal` (`71,8 → 58,5 °C`), `cpu-little0-thermal` (`68,2 → 59,0 °C`) e `gpu0-thermal` (`57,6 → 55,1 °C`)! `0` unidades falhando; Wi-Fi, BT, IR, áudio 4/4 e mics seguem intactos.
- **Waydroid pronto no kernel atual:** confirmados `CONFIG_ANDROID_BINDER_IPC=y`, `CONFIG_ANDROID_BINDER_DEVICES="binder,hwbinder,vndbinder"`, `CONFIG_MEMFD_CREATE=y`, `CONFIG_PSI=y`, `CONFIG_CGROUP_FREEZER=y`, `OVERLAY_FS`, `SQUASHFS`, `VETH`, `BRIDGE`, `TUN`, `NF_TABLES` — **zero rebuild de kernel necessário para testar Waydroid!**
- **Cheip OS (`cheipstudio-cmyk/cheip-os`, GPLv3) clonado para estudo** (em `~/cheip-os-study`, fora do repo): 26 aparelhos (sem `xiaomi-begonia` ainda), arquitetura modular `devices/<codename>/`, shell `cheip-shell` (Rust + Slint + Smithay compositor próprio em DRM/KMS, sem checagem de aparelho no código!).

### Verificado ao vivo / Verified live (10ª rodada — Cold reboot, Earpiece, IR TV real, KDE Connect & UX!)
- **Reboot frio (43 s):** `0` unidades falhando (sistema e usuário); todos os drivers, `begonia-jackd`, `begonia-vold`, `begonia-clipboard-bar`, `begonia-perf-tune`, `/dev/lirc0`, `kmix` desvinculado, `QML_XHR_ALLOW_FILE_READ=1`, `wlan0` e preset `xiaomi,begonia.conf` sobem sozinhos.
- **Earpiece (`mt6359_begonia` `mode=rcv`):** **100% confirmado ao vivo** em hardware real — todas as 3 saídas de áudio (speaker, P2 e earpiece) limpas!
- **IR Blaster (`/dev/lirc0`):** **100% confirmado em TV real (AOC Roku)** enviando `NECext` `Vol-` (`EA C7 10 EF`) → `Vol+` (`EA C7 0F F0`) a 38 kHz / 33% duty.
- **KDE Connect ↔ Galaxy S23 Ultra:** pareado (`2aaf98eb58344710beb2ac3ade336503`) e **ping verificado**.
- **UX confirmada:** fileira numérica **`1–0`** no teclado, **Chromium `0.81`** sem banner de sandbox e retorno **`mornye://`**.
- **Barra de brilho (`configs/plasma-mobile/BrightnessItem.qml`):** corrigida corrida no cold boot (`plasmashell` iniciava antes do `plasma-powerdevil`, deixando `brightnessAvailable=false` e escondendo a barra). Adicionado retry leve de 2 s que desliga sozinho assim que o PowerDevil responde (zero ciclo de systemd).
- **Wi-Fi (`wlan_gen4m`):** confirmado ao vivo que o RSSI atualiza normalmente (ex.: 5 GHz `5745 MHz` `77%` → 2,4 GHz `2462 MHz` `70%`, mantendo `good` no tema `breeze-dark`).
- **Microfone (`audio-mt6785-mic` + `mt6359_begonia` `mic_en`, WIP):** ativado **`MTKAIF_PROTOCOL_2_CLK_P2`** (`0x0210`/`0x3900` no MT6359 e `0x80010000`/`0x39` no AP) + `MT6359_AUDIO_DIG_CFG` (`mtkaif_phase`, pois `0x30` estava fora de `0..42`). Ambos os canais **`L (AIN0)`** e **`R (AIN2)`** agora entregam amostras reais (`47.997 / 48.000` não-zeradas); falta calibração fina de fase + offset DC (`enable_hw=0` / `mic_en=0` por padrão seguro).

### Verificado ao vivo / Verified live (9ª rodada — Áudio 0–100% limpo, P2 automático, curva Android, ícone fone & notch/bordas curvas!)
- **`audio-mt6785/mt6785_afe_begonia.c`:**
  - Causa raiz da distorção acima do 3º–4º clique em **ambos** (falante e fone P2): o `mt6785-afe-pcm.c` de fábrica **não** seta `memif_32bit_supported`, e o PipeWire negociava `S32_LE` (MSB) enquanto o AFE operava em `8_24` (LSB, +48 dB de overflow digital).
  - Fix: **`only_s16=1`** (16-bit/48 kHz nativo limpo de 0% a 100%), **`i2s3_wlen32=1`** (mantém BCLK 64fs pro PLL do `TFA9874` travar mesmo em `S16_LE`), **hot-swap ao vivo** nos parâmetros `route_i2s3`/`route_adda` (troca sem parar a música) e `AFE_CONN_24BIT` (`0x0048`/`0x0994`) corretos.
- **`mt6359-begonia/mt6359_begonia.c`:**
  - Adicionada detecção real de fone P2 via **ACCDET EINT0** (sem regravar DTB): leitura ao vivo de `AD_EINT0CMPOUT` (`MT6359_ACCDET_CON26` bit 1: `0x2001` `cmp=0` plugado, `0x2003` `cmp=1` desplugado) em `jack_plugged`/`jack_raw`.
  - Ganho padrão do fone ajustado para **`hp_gain=6` (`+2 dB`)**.
- **`scripts/audio/begonia-jackd` + `.service` + `begonia-audio-out`:** serviço automático (~900 KB RAM, debounce 0,5 s) que alterna instantaneamente entre `hp` e `speaker` e mantém `/run/begonia-jack`.
- **`configs/plasma-mobile/AudioInfo.qml` + `configs/audio/begonia-audio.conf`:** barra superior do Plasma Mobile exibe **`audio-headphones-symbolic`** automaticamente quando o fone P2 está plugado (via `QML_XHR_ALLOW_FILE_READ=1`) e volta ao ícone de alto-falante ao desplugar.
- **`scripts/audio/begonia-vol` + `begonia-vold` + `.service`:** curva perceptual estilo Android de **14 passos (~3 dB cada)**: `Mudo (0%) ↔ 20% (-42 dB) → 23 → 26 → 29 → 33 → 37 → 42 → 47 → 53 → 60 → 68 → 77 → 88 → 100% (0 dB)` + **hold-to-repeat** em userspace (`0,38 s` delay, `0,08 s` repeat — já que `mt6779-keypad` não expõe `EV_REP`) e OSD nativo (`osdService.volumeChanged`). `kmix` `increase_volume`/`decrease_volume` desvinculados ao vivo.
- **`configs/plasma-mobile/xiaomi,begonia.conf`:** preset oficial KDE Plasma Mobile (`/usr/share/plasma-mobile-device-presets/xiaomi,begonia.conf`, auto-detectado pelo `plasma-mobile-envmanager`): `statusBarHeight=84`, `leftPadding=32`, `rightPadding=32`, `centerSpacing=120` (px físicos) — limpa o notch gota d'água e os cantos curvos do `begonia` em **todo o sistema**.

### Verificado ao vivo / Verified live (8ª rodada — Fones P2 `HPL`/`HPR` FUNCIONANDO!)
- **`mt6359_begonia` (`mode=hp`):** **áudio real confirmado nos fones P2 (3.5 mm)** via `MTKAIF` (`GPIO189..194 MODE 1`) -> `MT6359`!
- **`scripts/audio/begonia-audio-out`:** utilitário instantâneo para alternar entre `speaker`, `hp`, `rcv` e `both` (mutando `TFA9874` `0x00=0x0001` e desligando `route_i2s3` no modo fone/earpiece para não tocar juntos!).

### Adicionado / Added (7ª rodada — Chromium Mobile-first como padrão)
- **`configs/chromium/chromium-mobile.sh` + `chromium.desktop`:** instalado `chromium 159.0.8154.58-r1` com `--ozone-platform=wayland`, `--enable-wayland-ime`, `--wayland-text-input-version=3`, `--top-chrome-touch-ui`, `--touch-events=enabled`, `--force-device-scale-factor=1.2` (`450 px` lógicos -> layout mobile nativo!), overscroll, `PAN_MESA_DEBUG=noafbc` e `MESA_NO_ERROR=1`.
- Definido como navegador padrão (`xdg-settings` + `xdg-mime` + `kdeglobals`).
- Removidos os 4 atalhos `webapp-*.desktop` e ocultado `org.kde.angelfish.desktop` (`NoDisplay=true`, `Hidden=true`, mantendo o metapacote `postmarketos-ui-plasma-mobile-web` íntegro).

### Adicionado / Added (6ª rodada — Fileira numérica 1-0 + Fix Panfrost Mornye + Boost)
- **`scripts/clipboard/begonia-clipboard-bar.py` + `edge-back-daemon.py`:** adicionada fileira numérica permanente **`1 2 3 4 5 6 7 8 9 0`** estilo Gboard logo abaixo da barra de área de transferência (`key:<digit>` via `uinput`, feedback háptico, zero perda de foco).
- **`Mornye` (`com.zarz.mornye`):** diagnosticado `panfrost 13040000.gpu` `TRANSLATION_FAULT_3` / `JOB_BUS_FAULT` / `gpu sched timeout` (travadas de 500 ms por frame no Mali-G76). Aplicado override Flatpak `PAN_MESA_DEBUG=noafbc`, `MESA_NO_ERROR=1`, `GDK_GL=gles`.
- **`scripts/perf/begonia-perf-tune.sh`:** piso ajustado para `policy0=1.175 GHz`, `policy6=1.419 GHz`, `gpu min=520 MHz` (ainda escala dinamicamente até `2.0 / 2.05 GHz` e `900 MHz`) + cache de fontes atualizado (`fc-cache`).

### Adicionado / Added (5ª rodada — Barra de Clipboard estilo Gboard)
- **`scripts/clipboard/begonia-clipboard-bar.py` + `.service`:** faixa flutuante GTK4/`Gtk4LayerShell` (`KeyboardMode.NONE`, zero perda de foco) que aparece automaticamente acima do `plasma-keyboard` quando `org.kde.kwin.VirtualKeyboard.visible` fica `true`. Guarda os últimos 12 itens via `wl-paste --watch cliphist store`, e tocar em qualquer chip copia + cola automaticamente (`Ctrl+V`, ou `Ctrl+Shift+V` em terminais via `begonia-back-ctx`).
- **`scripts/edge-back/edge-back-daemon.py`:** adicionados comandos `paste` (`KEY_LEFTCTRL` + `KEY_V`) e `paste_shift` (`KEY_LEFTCTRL` + `KEY_LEFTSHIFT` + `KEY_V`).
- **`scripts/kwin-begonia-back-ctx/contents/code/main.js`:** informa também a classe da janela ativa para `org.begonia.ClipboardBar.SetActiveClass`.

### Corrigido / Fixed (4ª rodada — gesto voltar borda direita + KDE Connect mDNS)
- **`scripts/edge-back/android-back-gesture.py`:** substituída a superfície fullscreen por uma janela compacta `72x200` ancorada diretamente na borda física `LEFT` ou `RIGHT` + `margin TOP` acompanhando exatamente a coordenada Y do dedo! Corrige tanto o deslocamento da borda direita quanto a altura fixa no topo.
- **`configs/nftables/51_kdeconnect.nft`:** liberado também **mDNS (`udp dport 5353`)** e **`igmp`**. Note 8 Pro passou a descobrir o Galaxy S23 Ultra (`2aaf98eb58344710beb2ac3ade336503` em `192.168.3.104`) via Avahi!

### Adicionado / Added (3ª rodada — instalado no aparelho sem emitir som)
- **KDE Connect `26.08.3`:** instalado e em execução (`kdeconnectd`, ID `f030cbe526e143b4a3c76477dcc46ab2`) com regra persistente de firewall em `configs/nftables/51_kdeconnect.nft` (TCP/UDP `1714-1764`).
- **6 módulos instalados em `/lib/modules/6.16.4/extra/` e carregados sem erro:** `mt6785_afe_begonia_mic` (`card 1: mt6785mic` em `enable_hw=0` seguro), `mt6359-accdet`, `lvts_thermal`, `auxadc_thermal`, `ov8856` e `ov02a10`. `0` unidades falhando.
- **Mapa I2C de câmera extraído do DTBO stock (`/dev/sdc36`):** documentado em `docs/CAMERA-STATUS.md` / `.en.md` (`camera_main@1a`, `camera_sub@2d`, `camera_main_two@10`, `subpmic_ldo@64`).

### Adicionado / Added (2ª rodada — compilação offline no PC, sem alterar o aparelho)
- **`scripts/`:** sincronizados em modo read-only todos os scripts do celular (`edge-back-daemon.py`, `edge-back-gesture.sh`, `android-back-gesture.py`, units systemd, KWin script `begonia-back-ctx`, `agy-rc-supervisor.sh`, `begonia-agy-rc.service` e `install-arm64-deb`).
- **`audio-mt6785-mic/`:** driver experimental de captura `VUL12`/`UL1` (`enable_hw=0` seguro por padrão), compilado com sucesso no `6.16.4` (`109 KB`).
- **Módulos upstream compilados no `6.16.4` (em staging no PC):** `mt6359-accdet.ko.zst` (131 KB), `lvts_thermal.ko.zst` (108 KB, suporta `mediatek,mt6785-lvts`!), `auxadc_thermal.ko.zst` (100 KB), `ov8856.ko.zst` (148 KB) e `ov02a10.ko.zst` (141 KB).
- **`patches/0021-power-supply-mt6359-fgadc-invert-current-polarity.patch`:** corrige polaridade invertida de `current_now` no `mt6359-fgadc` para o próximo build de kernel.
- **`packaging/build-zips.sh` + `packaging/README.md`:** gerador reproduzível de zips **fastboot** + **TWRP** (`--dry-run` validado).
- **`docs/CAMERA-STATUS.md` / `.en.md`:** mapa honesto e técnico do bloqueio de câmera (`seninf` + `camsys` V4L2/ISP).

### Adicionado / Added
- **IR Blaster (`patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi`):** `pwm-ir-tx` em `GPIO 26` / `PWM_0` (`pwm0@11006000`). Auto-carregado no cold boot (`pwm_mediatek` + `pwm_ir_tx` + `rc_core`), `/dev/lirc0` (`root:plugdev 0660`), burst 38 kHz / 33% duty verificado.
- **`mt6359-begonia/`:** driver analógico out-of-tree para fones P2 (`HPL`/`HPR`), earpiece (`RCV`) e gerador senoidal interno (`hp_sgen`/`rcv_sgen`). Registradores verificados no PMIC real (`DEC_CON0/1/6/13/14`, `ZCD_CON2/3`).
- **`configs/`:** `modprobe.d` (`mt6785-afe.conf`, `tfa9874.conf`), `systemd/mediatek-wifi.service.d/10-bt.conf`, `udev/99-lirc.rules` e `xdg-desktop-portal/portals.conf`.
- **Documentação bilíngue completa:** `README.md` (PT-BR padrão), `README.en.md` (EN), `AGENTS.md`, `docs/HANDOFF-COMPLETO.md` / `.en.md`, `docs/MOBILE-UX-E-APPS.md` / `.en.md`. Original preservado em `docs/ORIGINAL-README.es.md`.

### Corrigido / Fixed
- **`audio-mt6785/mt6785_afe_begonia.c`:** `map_afe_irq()` agora usa `mediatek,mt6785-sysirq` + `IRQ_TYPE_LEVEL_LOW` (`MT_SYSIRQ 184 Level`); cadeia completa `APLL2` (`div3 = 12288001 Hz` pedindo `12289000`); `HD_EN = 0` em `AFE_I2S_CON3` (`0x00020a0b` para `S32_LE`); `AFE_CONN_24BIT |= 0x3`; `hrtimer_try_to_cancel` fora do spinlock (fim do deadlock ao parar playback); `enable_hw = true` por padrão.
- **`tfa9874-begonia/tfa9874_begonia.c`:** sequência exata decodificada de `/vendor/firmware/tfa98xx.cnt` (`9874_dummy.patch`, sem DSP proprietário) + `always_on = true` + `keepalive_work` de 1s (`0x00=0x0018`, `0x01=0x0004`, `0x03=0x0c74`). **Áudio confirmado cristalino ao vivo.**
- **Ordem de boot Wi-Fi + Bluetooth:** `bt_mtk_wmt` movido para `ExecStartPost` de `mediatek-wifi.service.d/10-bt.conf` — `wlan0` e `hci0` sobem sozinhos no cold boot.
- **UX Mobile & Portals:** resolvido deadlock do `xdg-document-portal`, instalado `xdg-desktop-portal-gnome`, teclado virtual corrigido para `org.kde.plasma.keyboard.desktop`, gesto de voltar animado estilo Android contextual (`KEY_ESC` vs `KEY_BACK`), apps trocados para `GTK4`/`libadwaita` (`loupe`, `gnome-clocks`, `gnome-weather`, `gnome-calculator`, `gnome-calendar`, `gnome-usage`), `0` unidades com falha.
- **Antigravity autostart (`begonia-agy-rc.service`):** renomeado para não ser deletado por `agy remote-control start`, com `KillMode=process`, `GODEBUG=netdns=cgo` e espera por DNS.

### Verificado Negativo / Confirmed Not Working
- **`fp-wakeup` (`GPIO4`/`IRQ31`):** `0` interrupções mesmo com `pulse_reset=1`; `vfp` desativado; exige inicialização SPI via TEE proprietário (`Trustonic`/`Beanpod`). Descarregado e não persistido.

## [2026-12-27] — Wi-Fi, Bluetooth 5.0 Nativo e DTB de Áudio
- `bt-mtk-wmt`: driver nativo BlueZ com workaround `HCI_OP_READ_SYNC_TRAIN_PARAMS` (`0x0c77`).
- `patches/0019-mt6785-xiaomi-begonia-audio-i2c6.dtsi`: `afe-begonia`, `i2c6` / `amplifier@34`, `aud-i2s3-pins`, `aud-pmic-pins`, `vaud18 always-on`.
- Workflows `build-begonia-drivers.yaml`, `build-begonia-dtb.yaml` e `build-bt-module.yaml`.
