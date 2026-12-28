# AGENTS.md — Handoff & Regras para Agentes de IA

Se você é um agente de IA (Antigravity, Claude, Codex, etc.) assumindo este repositório, **leia este arquivo inteiro antes de rodar qualquer comando no dispositivo.**

## 1. Regras Obrigatórias do Projeto

1. **Idioma:** responda sempre em **português** conciso para o usuário.
2. **GitHub sempre atualizado:** **toda mudança testada e confirmada funcionando no hardware real** deve ser commitada, documentada em **PT-BR (padrão) e inglês** e enviada para `PedrinSEP/begonia-pmos-wifi`.
3. **Sem segredos no repo:** nunca commitar tokens GitHub, senhas pessoais ou blobs proprietários (`*.cnt`, `tfa98xx_music.bin`, `audio_device.xml`, `*.img`, `*.dtb`, `*.ko*`).
4. **Padrão de qualidade:** sempre faça **dupla verificação pós-reboot** no hardware real antes de afirmar que algo está pronto.
5. **Segurança no celular:**
   - **SEMPRE** faça backup de `/dev/sdc34` (`boot`) no celular **e** no PC antes de gravar um novo DTB/boot.img.
   - **NUNCA** rode `rmmod wmt_drv` (trava em kernel D-state; se um reboot travar nele, use `sync; sudo systemctl reboot --force`).
   - **NUNCA** quebre Wi-Fi (`wlan0`), Bluetooth (`hci0`) ou áudio do alto-falante (`TFA9874` + `mt6785_afe_begonia`).
   - **NUNCA** altere phandles existentes ao editar o DTB diretamente com `dtc` (adicione novos nós apenas no final / com phandles maiores que o maior existente).
6. **UX Mobile-first:** o usuário quer a experiência mais próxima possível de um smartphone de fábrica — sempre prefira apps **`GTK4`/`libadwaita`** ou **Kirigami** feitos para toque; nada de UI desktop adaptada.
7. **Build rápido:** prefira cross-compile local em `~/.local/var/pmbootstrap/chroot_native` (~15s) em vez de esperar workflows lentos no GitHub Actions.

## 2. Estado Atual Verificado (2026-12-28)

- **Dispositivo:** Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MT6785), postmarketOS edge, kernel `6.16.4` (`minorum/linux` @ `3a1ea7694219eb2fd513f0e630f2a882eab5c86f`).
- **Acesso:** `user@192.168.3.105` (Wi-Fi SSH sem senha) | USB NCM `10.42.0.1` ou `172.16.42.1`.
- **Saúde:** `0` unidades systemd de sistema com falha, `0` unidades de usuário com falha.
- **Funcionando e persistente após cold reboot:**
  - Wi-Fi `wlan0` (2.4 / 5 GHz) + Bluetooth 5.0 `hci0` (`00:00:46:76:63:01`) via `configs/systemd/mediatek-wifi.service.d/10-bt.conf`.
  - Alto-falante (`TFA9874` `0x34` + `mt6785_afe_begonia`, `MT_SYSIRQ 184 Level`, `APLL2` `12288001 Hz`, `HD_EN=0`, `0x00=0x0018`, `0x01=0x0004`, `0x03=0x0c74`).
  - IR Blaster (`/dev/lirc0`, `pwm_mediatek` + `pwm_ir_tx`, `GPIO 26` / `PWM_0` `MODE 1`, `root:plugdev 0660`, burst 38 kHz testado).
  - Gesto de voltar inteligente estilo Android (`edge-back-gesture` sistema + `android-back-gesture` GTK4/Cairo/LayerShell + KWin script `begonia-back-ctx` enviando `KEY_ESC` para modais/diálogos e `KEY_BACK` para apps normais).
  - Portais corrigidos (`xdg-document-portal` sem deadlock + `xdg-desktop-portal-gnome` como FileChooser).
  - Apps mobile atualizados (`loupe`, `gnome-clocks`, `gnome-weather`, `gnome-calculator`, `gnome-calendar`, `gnome-usage`, `angelfish`, `Mornye 5.6.1 aarch64` Flatpak + 9 extensões `.sflx`).
  - `begonia-agy-rc.service` (container `agy-box`, instância `begonia-pmos` — **não** use o nome `agy-remote-control.service` pois `agy remote-control start` apaga essa unit!).
- **Testado em registradores (aguarda teste físico):**
  - `mt6359_begonia.ko.zst` (instalado em `/lib/modules/6.16.4/extra/`, **não** autoloadado). `mode=hp|rcv|hp_sgen|rcv_sgen|off`.

## 3. Pontos Críticos de Hardware (Não Esqueça!)

- **Firmware Wi-Fi:** `/lib/firmware/` (raiz!), nunca `/lib/firmware/mediatek/`.
- **AFE IRQ:** **OBRIGATÓRIO** mapear via `"mediatek,mt6785-sysirq"` + `IRQ_TYPE_LEVEL_LOW` (direto no `gic-v3` dá `-EINVAL` ou IRQ storm de 100k IRQs!).
- **AFE I2S3:** `HD_EN` (`BIT(12)` de `AFE_I2S_CON3`) **tem que ser `0`** (`0x00020a0b` em `S32_LE`) para o `TFA9874` travar.
- **Clock APLL2 div3:** pedir `12289000` Hz ao CCF para arredondar em divisor `16` (`196608001 / 16 = 12288000 Hz`).
- **TFA9874:** usa `9874_dummy.patch` (sem DSP blob proprietário) — sequência decodificada de `/vendor/firmware/tfa98xx.cnt` (`/dev/sdc39`).
- **Wayland:** `WAYLAND_DISPLAY=wayland-1` (não `wayland-0`). Teclado virtual: `/usr/share/applications/org.kde.plasma.keyboard.desktop`.
- **Fingerprint (`fp_wakeup`):** **NÃO funciona** — `GPIO4`/`IRQ31` fica em `0` sem inicialização SPI via TEE (`Trustonic`/`Beanpod`). Não perder tempo retestando sem TEE.

### Já compilados no PC (prontos para instalar quando o usuário estiver perto do celular)
- `~/pmos-begonia-build/compiled-staging/` contém (todos `6.16.4 SMP preempt mod_unload aarch64`):
  - `mt6785_afe_begonia_mic.ko.zst` (`audio-mt6785-mic/`, captura `VUL12`/`UL1`, `enable_hw=0` seguro)
  - `mt6359-accdet.ko.zst` (detecção de fone P2)
  - `lvts_thermal.ko.zst` (suporte nativo `mediatek,mt6785-lvts`) + `auxadc_thermal.ko.zst`
  - `ov8856.ko.zst` + `ov02a10.ko.zst` (sensores I2C de câmera; falta pipeline `seninf`+`camsys`)
- Patch pronto para próximo build de kernel: `patches/0021-power-supply-mt6359-fgadc-invert-current-polarity.patch` (fix do sinal negativo de `current_now` / `upower`).
- Scripts de gestos/KWin/`agy-rc`/`.deb` **já sincronizados** em `scripts/`.
- Empacotamento reproduzível **fastboot + TWRP** pronto em `packaging/build-zips.sh`.

## 4. Próximos Passos Recomendados

1. **Testar fisicamente** `mt6359_begonia` (fones P2 `mode=hp` / `hp_sgen` e earpiece `mode=rcv` / `rcv_sgen`).
2. **Instalar e testar os 6 módulos pré-compilados** (`mt6785_afe_begonia_mic`, `mt6359-accdet`, `lvts_thermal`, `auxadc_thermal`, e checar DT de `accdet`/térmico).
3. **Aplicar patch `0021`** no próximo rebuild do kernel para corrigir `upower`/bateria (`current_now` positivo ao carregar).
4. **Gerar os 2 zips finais** com `packaging/build-zips.sh` (**fastboot** + **TWRP**).
5. **Longo prazo:** câmera (`seninf` + `camsys` V4L2/ISP — ver `docs/CAMERA-STATUS.md`) e polimento fino das animações de recentes no Plasma Mobile.

## 5. Onde Ler Mais

- PT-BR: `README.md`, `docs/HANDOFF-COMPLETO.md`, `docs/MOBILE-UX-E-APPS.md`, `docs/PESQUISA-DRIVERS-BEGONIA.md`
- EN: `README.en.md`, `docs/HANDOFF-COMPLETE.en.md`, `docs/MOBILE-UX-AND-APPS.en.md`
