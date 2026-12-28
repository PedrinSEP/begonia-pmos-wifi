# Handoff Técnico Completo — `xiaomi-begonia` (postmarketOS `6.16.4`)

> **Idioma:** **Português** | [English](HANDOFF-COMPLETE.en.md)

Este documento reúne **todas as descobertas de hardware, soluções verificadas, bugs enfrentados e procedimentos de build/flash/rollback** para que qualquer desenvolvedor ou agente de IA consiga assumir o projeto do ponto exato em que parou.

---

## 1. Ambiente e Partições

- **Aparelho:** Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`, MediaTek MT6785)
- **OS:** postmarketOS edge, KDE Plasma Mobile, Wayland (`WAYLAND_DISPLAY=wayland-1`)
- **Kernel:** `6.16.4 #3-postmarketos-mediatek-mt6785 SMP PREEMPT aarch64` (`minorum/linux` @ `3a1ea7694219eb2fd513f0e630f2a882eab5c86f`)
- **Vermagic obrigatório:** `6.16.4 SMP preempt mod_unload aarch64`
- **Acesso SSH:**
  - Wi-Fi: `user@192.168.3.105` (chave SSH sem senha)
  - USB NCM: `10.42.0.1` (tether NM) ou `172.16.42.1`
- **Partições relevantes:**
  - `/dev/sdc34` — `boot` (64 MB, contém kernel + ramdisk + DTB)
  - `/dev/sdc36` — `dtbo` stock (4 MB, fonte de verdade para pinos/IRQ de fábrica)
  - `/dev/sdc39` — `vendor` stock (read-only, contém `/vendor/firmware/tfa98xx.cnt` e `/vendor/etc/audio_device.xml`)

### Backups obrigatórios (mantidos fora do Git, no PC e no celular)
- `boot-backup-pre-audio-dtb.img` (64 MB) — antes do DTB de áudio
- `boot-backup-pre-ir-dtb.img` (64 MB) — DTB de áudio funcionando, antes do IR Blaster

---

## 2. Como os Drivers Funcionam (e as Descobertas Críticas)

### 2.1 Áudio do Alto-falante (`mt6785_afe_begonia` + `tfa9874_begonia`) — ✅ Verificado ao vivo

**Por que o áudio inicialmente não saía som mesmo com DMA rodando (e como foi resolvido):**
1. **`request_irq(298): -22` e IRQ storm de 100k IRQs:**
   - Causa: `map_afe_irq()` apontava direto para `arm,gic-v3`, que rejeita `IRQ_TYPE_LEVEL_LOW` ou dispara tempestade em `LEVEL_HIGH`.
   - Fix: usar **`of_find_compatible_node(NULL, NULL, "mediatek,mt6785-sysirq")`** com `IRQ_TYPE_LEVEL_LOW` -> resulta em **`MT_SYSIRQ 184 Level mt6785-afe`** (`irq_hits=23..58`, `poll_hits=0`).
2. **Árvore de clock `APLL2` ausente + divisor errado (`div3` arredondando para `17`):**
   - Fix: habilitar a cadeia completa `apll2` (`196608001 Hz`) -> `top_audio2` -> `top_audio_eng2` (`apll2_d8 = 24576000 Hz`) -> `top_apll_i2s3` -> `top_apll12_div3` (`12288001 Hz`, **pedindo `12289000` Hz ao CCF para arredondar para divisor `16`**) + `aud_24m`, `aud_apll2_tuner`, `aud_dac_predis`, `aud_conn_i2s`.
3. **`HD_EN = 1` impedia o `TFA9874` de travar no I2S3:**
   - Fix: limpar `BIT(12)` (`HD_EN = 0`) em `AFE_I2S_CON3`, manter **`i2s3_wlen32 = 1`** (BCLK 64fs pro PLL do `TFA9874`) e usar `AFE_CONN_24BIT` (`0x0048`) / `AFE_CONN_24BIT_1` (`0x0994`) = `0xffffffff`.
   - **Saturação acima do 3º–4º clique (falante & P2):** o `mt6785-afe-pcm.c` de fábrica **não** seta `memif_32bit_supported`; o PipeWire enviava `S32_LE` (MSB) em modo `8_24` (LSB, +48 dB). Fix: **`only_s16 = 1`** (16-bit/48 kHz nativo, limpo de 0% a 100%) + hot-swap ao vivo em `route_i2s3`/`route_adda`.
4. **Deadlock/reboot ao parar `speaker-test`:**
   - Causa: `hrtimer_cancel()` chamado dentro de `spin_lock_irqsave()`.
   - Fix: usar `hrtimer_try_to_cancel()` dentro do lock e `hrtimer_cancel()` somente em `mt6785_pcm_close()`.
5. **`TFA9874` mudo mesmo com I2S3 válido:**
   - Descoberta: `/vendor/firmware/tfa98xx.cnt` (646 B, extraído de `/dev/sdc39`) usa **`9874_dummy.patch`** — **não precisa de DSP blob proprietário!**
   - Fix: aplicar a sequência exata de bitfields decodificada do `tfa98xx.cnt` + perfil `speaker` (`REV=0x0c74`, `0x20=0x2890`, `0x23=0x0019`, `0x02=0x22c8`, etc.) com `always_on = true` e `keepalive_work` de 1s mantendo **`0x00=0x0018` (`AMPE|DCA`, `PWDN=0`)** e **`0x01=0x0004` (`MANSCONF=1`)** mesmo após cold reboot.

Persistência:
- `/etc/modprobe.d/mt6785-afe.conf`: `options mt6785_afe_begonia enable_hw=1`
- `/etc/modprobe.d/tfa9874.conf`: `options tfa9874_begonia always_on=1`

### 2.2 Fones P2 (`HPL`/`HPR`) e Earpiece (`RCV`) (`mt6359_begonia`) — 🧪 Registradores OK

- Fonte: [mt6359-begonia/mt6359_begonia.c](../mt6359-begonia/mt6359_begonia.c).
- Obtém o `regmap` do parent `1000d000.pwrap:pmic` (`struct mt6397_chip`).
- Executa a sequência exata de `sound/soc/codecs/mt6359.c` (`SUPPLY_SEQ_*`, `hp_main_output_ramp`, `hp_aux_fb_ramp`, `hp_pull_down`, `hp_vol_ramp`, `mt_rcv_event`, `SGEN`).
- Controle em runtime via `/sys/module/mt6359_begonia/parameters/mode`:
  - `off` (padrão seguro), `hp` (fones P2), `rcv` (earpiece), `hp_sgen` / `rcv_sgen` (senoide interna do MT6359).
- Verificado no PMIC real sem afetar o `TFA9874`:
  - `mode=hp`: `DEC_CON0=0x3aff`, `DEC_CON1=0x7703`, `DEC_CON13=0x0001`, `DEC_CON14=0x0015`, `ZCD_CON2=0x0408` (`0 dB`).
  - `mode=rcv`: `DEC_CON0=0x0009`, `DEC_CON6=0x009b`, `DEC_CON13=0x0001`, `DEC_CON14=0x0015`, `ZCD_CON3=0x0008` (`0 dB`).
  - `mode=off`: desliga limpo (`DEC_CON0=0x0000`, `DEC_CON13=0x0010`, `DEC_CON14=0x0000`).
- **Mapeamento de microfones (de `/vendor/etc/audio_device.xml`, para próxima etapa `UL1`):**
  - `builtin_Mic_Mic1`: `MISO0_MUX=UL1_CH1`, `MISO1_MUX=UL1_CH1`, `ADC_L_Mux=Left Preamplifier`, `PGA_L_Mux=AIN0`.
  - `builtin_Mic_Mic2`: `MISO0_MUX=UL1_CH2`, `MISO1_MUX=UL1_CH2`, `ADC_R_Mux=Right Preamplifier`, `PGA_R_Mux=AIN2`.

### 2.3 IR Blaster (`pwm-ir-tx`) — ✅ Verificado em silício real

- Confirmado direto do DTBO stock (`/dev/sdc36`): **`GPIO 26`, `FUNC 1` (`PWM_0`) = `pwm0@11006000` canal 0**.
- Patch: [patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi](../patches/0020-mt6785-xiaomi-begonia-ir-tx.dtsi).
- Ao editar o DTB diretamente com `dtc`, foram adicionados **apenas** `/ir-tx`, `/soc/pinctrl@10005000/irtx-pins` (`phandle = 0x88`) e ativado `/soc/pwm@11006000` (`phandle = 0x89`) — **zero phandles existentes deslocados**.
- Pós-reboot: `pwm_mediatek`, `pwm_ir_tx` e `rc_core` auto-carregam; `/dev/lirc0` (`root:plugdev 0660` via `configs/udev/99-lirc.rules`); registrador `GPIO MODE3` (`0x10005330`) = `0x00111110` (`GPIO26 = mode 1`); teste `38 kHz / 33% duty` gravou `28 bytes` sem erro.

### 2.4 Wi-Fi + Bluetooth 5.0 (Ordem de Boot) — ✅ Verificado em cold reboot

- **Problema anterior:** carregar `bt_mtk_wmt` em `/etc/modules-load.d/` causava race com `wmt_drv`/`mediatek-wifi.service` (`func(3) pwr_on fail(-3)` e `No default controller available`).
- **Fix:** remover `/etc/modules-load.d/bt-mtk-wmt.conf` e colocar o drop-in [configs/systemd/mediatek-wifi.service.d/10-bt.conf](../configs/systemd/mediatek-wifi.service.d/10-bt.conf), que recarrega `bt_mtk_wmt`, roda `rfkill unblock bluetooth` e reinicia `bluetooth.service` após o Wi-Fi subir.
- **Resultado:** em cold reboot, `wlan0` (`192.168.3.105`) e `hci0` (`00:00:46:76:63:01`, `Powered: yes`) sobem sozinhos.

### 2.5 Sensor de Digital (`fp_wakeup`) — ❌ Não funciona sem TEE

- DTBO stock confirma `goodix,goodix-fp` em `spi0`, `fpc,gpio_irq = 4`.
- `IRQ 31` (`mt-eint 4 Edge`, `gpio-516`) ficou em `0` interrupções mesmo com `pulse_reset=1`; `gpio-516` preso em `hi`; regulador `vfp` (`MT6360 LDO1`) `disabled` (`1.8V`, 0 consumidores).
- Motivo: sensores capacitivos exigem inicialização SPI via TEE proprietário (`Trustonic`/`Beanpod`) para armar o IRQ de toque.
- Módulo descarregado e **não** persistido.

### 2.6 Antigravity CLI (`begonia-pmos`) Autostart — ✅ Resolvido

- Ativado `sudo loginctl enable-linger user`.
- **Armadilha descoberta:** `agy remote-control start` **deleta qualquer unit chamada `agy-remote-control.service`!**
- Fix: criar **`~/.config/systemd/user/begonia-agy-rc.service`** (`Type=simple`, `KillMode=process`, `Restart=always`, `RestartSec=10`) executando `~/.local/bin/agy-rc-supervisor.sh`, que garante o container `agy-box` de pé, espera DNS (`daily-cloudcode-pa.googleapis.com`) e usa `GODEBUG=netdns=cgo`.

---

## 3. Como Extrair os Arquivos de Referência da Partição `vendor` Stock (Read-Only)

Caso você precise consultar `tfa98xx.cnt` ou `audio_device.xml` (eles não são commitados neste repositório por serem arquivos proprietários):
```bash
# No celular (somente leitura!):
sudo mkdir -p /tmp/vendor-ro
sudo mount -o ro /dev/sdc39 /tmp/vendor-ro
cp /tmp/vendor-ro/firmware/tfa98xx.cnt ~/
cp /tmp/vendor-ro/etc/audio_device.xml ~/
sudo umount /tmp/vendor-ro
```

---

## 4. Como Configurar o Cross-Compile Local (~15s)

1. Tenha o `chroot_native` do `pmbootstrap` instalado em `~/.local/var/pmbootstrap/chroot_native` (com `aarch64-alpine-linux-musl-gcc`, `make`, `dtc`, `zstd`).
2. Prepare a árvore do kernel `6.16.4` (`minorum/linux` @ `3a1ea7694219eb2fd513f0e630f2a882eab5c86f`) em `$CHROOT/tmp/ksrc` usando `bt-mtk-wmt/kernel.config`, limpando `CONFIG_LOCALVERSION` e desativando `CONFIG_LOCALVERSION_AUTO`, e rode `make ARCH=arm64 modules_prepare`.
3. Compile qualquer módulo com `KBUILD_MODPOST_WARN=1` (ver comando no [README.md](../README.md)).
4. Copie `*.ko.zst` para `/lib/modules/6.16.4/extra/` no celular e rode `sudo depmod -a`.

---

## 5. Limitações Conhecidas e Próximos Trabalhos

- **`upower` / bateria:** `mt6360-chg` mostra `Charging`, mas `mt6359-fgadc` reporta `current_now` negativo (`-808716` uA), confundindo o ícone da interface.
- **Térmico:** nenhum `thermal_zone*` carregado atualmente (`CONFIG_MTK_LVTS_THERMAL=m`, `CONFIG_MTK_THERMAL=m`).
- **Microfones / ACCDET:** próximo passo após teste físico de fones P2 (`mt6359_begonia`).
- **Empacotamento:** futuramente gerar dois zips (**fastboot** e **TWRP**) reproduzíveis.
- **Pesquisa futura — CheipOS:** estudar a fundo o projeto **CheipOS** (vídeo ~15 min): proposta de rodar em ~1 GB de RAM, interface mobile própria e integração com **Waydroid** para apps Android. Avaliar tanto trazer ideias/melhorias para o nosso setup quanto a possibilidade de rodar o userspace/UI do CheipOS sobre o nosso kernel/drivers já validados do `xiaomi-begonia` (áudio, BT, Wi-Fi, IR, etc. funcionam independentemente da UI). Por isso, **não investir mais tempo refinando a UI do Plasma Mobile** até concluir essa avaliação.
- **Segurança:** se algum token antigo do GitHub foi usado anteriormente, revogue-o nas configurações do GitHub e use chave SSH ou um fine-grained PAT com escopo mínimo.
