# Nura Phase C Prep — Leitor de Digital (`FPC1511`) + Sensores / NFC (`xiaomi-begonia`, kernel `6.16.4`)

Preparação local da **Fase C** do port da base [Nura (`darkonline/nura-xiaomi-begonia`)](https://github.com/darkonline/nura-xiaomi-begonia) para o **Xiaomi Redmi Note 8 Pro (`xiaomi-begonia`)** com kernel `6.16.4`.

> **Aviso de escopo:** Este diretório contém apenas artefatos **open-source** preparados localmente. **Nenhum blob proprietário** (como `fpc-ta.elf`) está incluído aqui.

---

## 1. Atribuição e Separação de Licenças

Todo o código original desta fase é de autoria de **Kreata Media** (`darkonline/nura-xiaomi-begonia`, 2026), mantendo a separação estrita de licenças exigida pelo projeto upstream:

| Diretório | Conteúdo | Licença | Atribuição |
|---|---|---|---|
| `patches/` | 6 patches de kernel Linux `6.16.4` (DTS + drivers IIO/NFC) | **`GPL-2.0-only`** | Cabeçalhos originais `From: Kreata Media` preservados integralmente (não pode ser relicenciado para GPL-3.0) |
| `begonia-fp/` | Daemon `fpcd`, loader `fpc_run`, utilitários `fp_probe`/`fp_capture`, scripts, systemd/modprobe/PAM e patch `begonia_fpc` para `libfprint` | **`MIT`** | `Copyright (c) 2026 Kreata Media` — arquivo [`begonia-fp/LICENSE`](./begonia-fp/LICENSE) preservado |

---

## 2. Patches de Kernel (`patches/` — `GPL-2.0-only`)

1. **`0036-arm64-dts-mediatek-mt6785-xiaomi-begonia-Add-light-s.patch`**
   - Adiciona o sensor de luz ambiente **AMS TSL2591** (`0x39`) no barramento I2C de sensores e ajusta `proximity-near-level` do **STK3332** (`0x47`) de `70` para `100` (elimina falso "perto" constante).
2. **`0052-iio-light-tsl2591-Optional-board-calibration-of-lux-.patch`**
   - Adiciona suporte às propriedades DT opcionais `ams,lux-multiplier` e `ams,als-gain` no driver `tsl2591` (aritmética em 64 bits e proteção contra divisão por zero).
3. **`0053-arm64-dts-mediatek-mt6785-xiaomi-begonia-Calibrate-t.patch`**
   - Calibra o TSL2591 atrás do vidro escuro do `begonia`: `ams,als-gain = <428>` e `ams,lux-multiplier = <2000>`.
4. **`0067-nfc-number-targets-only-when-nfc_targets_found-takes.patch`**
   - Corrige erro `EINVAL` em `rawsock_connect()` ao ler cartões EMV multiprotocolo (ISO-DEP + MIFARE) no subsistema `net/nfc/core.c`.
5. **`0112-arm64-dts-mediatek-mt6785-xiaomi-begonia-Sensor-moun.patch`**
   - Define `mount-matrix` para o magnetômetro **AK09918** e corrige o eixo Z do **BMI120** para a convenção do `iio-sensor-proxy`.
6. **`0115-arm64-dts-mediatek-mt6785-xiaomi-begonia-enable-SPI0.patch`**
   - Habilita `&spi0` (`mediatek,pad-select = <0>`, `status = "okay"`) com o nó `fingerprint@0` (`compatible = "fpc,fpc1022"`, `spi-max-frequency = <4800000>`), vinculado ao `spidev` via `driver_override` em userspace.

---

## 3. Requisitos de Kernel e `spidev`

Para o funcionamento do leitor de digital `FPC1511` (`HWID 0x1023`):

1. **Configurações de kernel obrigatórias:**
   - `CONFIG_SPI_SPIDEV=m` — fornece `/dev/spidev0.0` para o daemon `fpcd` acessar o sensor via SPI0.
   - `CONFIG_COMPAT=y` — **obrigatório** no kernel `aarch64` para executar os binários estáticos **32-bit ARMv7** (`fpcd` / `fpc_run`).
2. **Tamanho do buffer do `spidev`:**
   - Instalar `begonia-fp/dist/begonia-fp.conf` em `/etc/modprobe.d/begonia-fp.conf`:
     ```conf
     options spidev bufsiz=262144
     ```
   - O script `begonia-fpcd.sh` valida `/sys/module/spidev/parameters/bufsiz >= 69632` (necessário para transferências de imagem SPI do FPC1511) e faz o bind via `driver_override` em `/sys/bus/spi/devices/spi0.0`.

---

## 4. Desativar o Módulo Experimental Antigo `fp_wakeup.ko`

Nosso módulo experimental antigo `fp_wakeup.ko` (em `fp-wakeup/fp_wakeup.c`) reivindica **`GPIO4`** (`fp_wakeup_irq`, borda de subida) e opcionalmente **`GPIO3`** (`fp_wakeup_rst`), que são **exatamente** as linhas GPIO utilizadas pelo `fpcd` via `/dev/gpiochip0` (`GPIO_RST = 3`, `GPIO_IRQ = 4`).

Antes de iniciar o `fpcd`, garanta que `fp_wakeup.ko` esteja **descarregado e desabilitado** no dispositivo:

```bash
# Descarregar se estiver ativo
sudo rmmod fp_wakeup 2>/dev/null || true

# Impedir carregamento automático futuro
echo "blacklist fp_wakeup" | sudo tee /etc/modprobe.d/blacklist-fp-wakeup.conf

# Remover de /etc/modules-load.d/ caso tenha sido adicionado manualmente
sudo rm -f /etc/modules-load.d/*fp_wakeup*.conf
```

---

## 5. Extração Local do `fpc-ta.elf` a partir de `/vendor`

O `fpcd` executa a Trusted Application (TA) stock da FPC (`FPC1511` SDK SW28.3, Microtrust TA) em userspace, sem TEE. Por ser software proprietário do fabricante, **`fpc-ta.elf` NÃO é distribuído neste repositório** e deve ser extraído localmente da partição `vendor` do **próprio telefone**:

- Origem na partição `vendor` stock do `xiaomi-begonia`:
  `/thh/ta/7778c03fc30c4dd0a319ea29643d4d4b.ta`
- Destino esperado no rootfs Linux (permissão restrita `root:root`, diretório `0700`):
  `/var/lib/begonia-fp/fpc-ta.elf`

Exemplo de extração local (montando a partição `vendor` em modo somente leitura no próprio aparelho ou de um backup local do seu `vendor.img`):

```bash
sudo install -d -m 0700 /var/lib/begonia-fp
sudo mount -o ro /dev/disk/by-partlabel/vendor /mnt
sudo install -m 0600 /mnt/thh/ta/7778c03fc30c4dd0a319ea29643d4d4b.ta /var/lib/begonia-fp/fpc-ta.elf
sudo umount /mnt
```

> Os templates cadastrados também ficam armazenados em `/var/lib/begonia-fp/templates.db` (somente `root`).

---

## 6. Compilação Cruzada de `fpcd` e `fpc_run` (Nota Crítica de Arquitetura)

> **Atenção:** Embora o `xiaomi-begonia` rode kernel `aarch64`, **`fpcd` e `fpc_run` DEVEM ser compilados como binários estáticos 32-bit ARM (`armhf` / `armv7`)**, e **NÃO `aarch64`**.
>
> Motivo: `fpc_run.c` carrega a TA stock `fpc-ta.elf` (que é um ELF 32-bit `EM_ARM` / `Elf32_Ehdr`) diretamente no mesmo espaço de endereçamento via `mmap` com `MAP_FIXED_NOREPLACE`, aplica relocações de 32 bits (`*(uint32_t *)r[j].r_offset = (uint32_t)import_fn(n)`) e salta diretamente para o código ARMv7 da TA. Por isso precisa de `-marm -static -Wl,-Ttext-segment=0x40000000` (desloca o loader para `0x40000000` para não colidir com o `PT_LOAD` da TA).

Comando de build (idêntico ao `sources/begonia-config/deploy.sh` do Nura):

```bash
# Instalar o cross-compiler ARMv7 32-bit no host Ubuntu/Debian:
sudo apt-get install gcc-arm-linux-gnueabihf

# Compilar fpcd (daemon principal)
arm-linux-gnueabihf-gcc -O2 -marm -static -Wall \
  -Wno-unused-result -Wno-unused-function -Wno-unused-variable \
  -Wl,-Ttext-segment=0x40000000 \
  -o begonia-fp/fpcd begonia-fp/fpcd.c

# Compilar fpc_run (ferramenta CLI de diagnóstico/teste direto da TA)
arm-linux-gnueabihf-gcc -O2 -marm -static \
  -Wl,-Ttext-segment=0x40000000 \
  -o begonia-fp/fpc_run begonia-fp/fpc_run.c
```

### Status do Toolchain Local (verificado nesta preparação)

- **Host (Ubuntu Noble):** possui `gcc` (`x86_64`) e `clang-18`/`lld-18`; `gcc-arm-linux-gnueabihf` (`4:13.2.0-7ubuntu1`) está disponível no `apt`, mas ainda não instalado.
- **`chroot_native` (pmbootstrap):** possui `x86_64-alpine-linux-musl-gcc`, `aarch64-alpine-linux-musl-gcc` (sem sysroot `musl-dev`/`libc.a` aarch64) e `clang-23`; **não** possui toolchain `armv7`/`armhf`.
- **Binários:** `fpcd` e `fpc_run` aguardam a instalação de `gcc-arm-linux-gnueabihf` no host para o build estático 32-bit ARMv7.

---

## 7. Instalação e Testes (`fprintd-enroll` / `fprintd-verify`)

Após aplicar os patches de kernel, compilar `fpcd` (ARMv7 estático), aplicar o patch `begonia-fp/dist/libfprint-0001-begonia_fpc-driver.patch` no pacote `libfprint` e extrair `/var/lib/begonia-fp/fpc-ta.elf`:

1. **Instalar arquivos no dispositivo:**
   - `/usr/lib/begonia-fp/fpcd` (`0755`)
   - `/usr/lib/begonia-fp/begonia-fpcd.sh` (`0755`)
   - `/etc/modprobe.d/begonia-fp.conf` (`0644`)
   - `/etc/systemd/system/begonia-fpcd.service` (`0644`)
   - `/etc/systemd/system/fprintd.service.d/begonia-fpc.conf` (`0644` — exporta `FP_BEGONIA_FPC=/run/begonia-fpcd.sock`)
   - `/etc/pam.d/fingerprint-auth` e `/etc/pam.d/postlogin` (opcional, para integração PAM/Plasma)

2. **Ativar serviços:**
   ```bash
   sudo systemctl daemon-reload
   sudo systemctl enable --now begonia-fpcd.service
   sudo systemctl restart fprintd.service
   sudo journalctl -u begonia-fpcd.service -n 20 --no-pager
   # Esperado: "fpcd: sensor ready, N template(s)"
   ```

3. **Cadastrar e verificar digital:**
   ```bash
   # Cadastrar dedo indicador direito (toque repetidamente no sensor traseiro até concluir)
   fprintd-enroll

   # Listar digitais cadastradas
   fprintd-list "$USER"

   # Verificar autenticação
   fprintd-verify
   ```
