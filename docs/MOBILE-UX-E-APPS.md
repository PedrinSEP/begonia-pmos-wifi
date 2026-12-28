# UX Mobile, Aplicativos `libadwaita` e Gesto de Voltar

> **Idioma:** **Português** | [English](MOBILE-UX-AND-APPS.en.md)

Resumo completo da varredura de interface móvel/toque aplicada no `pmos-begonia` para deixar a experiência o mais próxima possível de um smartphone de fábrica.

---

## 1. Gesto de Voltar Inteligente Estilo Android (Animado + Háptico)

Substituímos `lisgd` + script efêmero (que destruía o dispositivo `uinput` em 50 ms antes do KWin enxergá-lo) por uma arquitetura persistente em 3 camadas:

1. **Serviço de sistema (`/etc/systemd/system/edge-back-gesture.service`):**
   - Executa `/usr/local/bin/edge-back-daemon.py` mantendo um dispositivo `uinput` persistente (`begonia-edge-back`, `event4`) com `KEY_BACK`, `KEY_ESC`, `KEY_LEFTALT`, `KEY_LEFT`.
   - Expõe `/run/edge-back.fifo` (`0660 root:input`).
   - *Fix importante:* `INPUT_EVENT_FMT` usa inteiro **assinado** `i` (e não `I`) para detectar corretamente `ABS_MT_TRACKING_ID = -1`.
2. **Overlay animado de usuário (`~/.config/systemd/user/android-back-gesture.service`):**
   - GTK4 + Cairo + `Gtk4LayerShell` (`LD_PRELOAD=/usr/lib/libgtk4-layer-shell.so.0`, `WAYLAND_DISPLAY=wayland-1`).
   - Seta curva estilo Android 13/14 em 60 fps click-through + vibração háptica via `fbcli -E button-released`.
3. **KWin 6 Script (`begonia-back-ctx`):**
   - Em `~/.local/share/kwin/scripts/begonia-back-ctx/`, ativado por `kwinrc [Plugins] begonia-back-ctxEnabled=true`.
   - Publica `(class, caption, isDialog, isModal)` via DBus (`org.begonia.BackContext.Update`).
   - **Resultado:** envia automaticamente **`KEY_ESC`** em modais, diálogos e seletores de arquivo, e **`KEY_BACK`** em apps e navegadores normais!

> **Sincronizado!** Todos os scripts acima estão versionados em [scripts/](../scripts/) (`edge-back/`, `kwin-begonia-back-ctx/`).

---

## 2. Seletor de Arquivos & Portais (Fix Crítico)

- **Bug resolvido:** `xdg-document-portal` entrava em deadlock (`futex_do_wait`), travando o seletor de arquivos do Mornye (extensões `.sflx`).
- **Solução:** instalado **`xdg-desktop-portal-gnome` 51.0** e configurado [configs/xdg-desktop-portal/portals.conf](../configs/xdg-desktop-portal/portals.conf) (também em `kde-portals.conf`) com:
  ```ini
  [preferred]
  default=kde;gtk;
  org.freedesktop.impl.portal.FileChooser=gnome;gtk;kde;
  ```
- Verificado pós-reboot: `GetMountPoint` responde instantaneamente com `('/run/user/10000/doc',)`.

---

## 3. Troca de Apps para Versões Mobile (`GTK4`/`libadwaita`)

| Função | Removido / Ocultado | Instalado (Mobile-first) |
|---|---|---|
| Visualizador de fotos | `koko` | **`loupe`** (`GTK4`/`libadwaita`) |
| Relógio / Alarmes | `kclock` | **`gnome-clocks`** (`libadwaita`) |
| Clima | `kweather` | **`gnome-weather`** (`libadwaita`) |
| Calculadora | `kalk` | **`gnome-calculator`** (`libadwaita`) |
| Calendário | `calindori` | **`gnome-calendar`** (`libadwaita`) |
| Monitor de recursos | `plasma-systemmonitor` | **`gnome-usage`** (`libadwaita`) |
| Player de música | `elisa` (removeu 36 deps desktop: VLC, JACK, `ffmpeg7`) | **`Mornye 5.6.1 aarch64`** Flatpak + 9 extensões `.sflx` |
| Navegador padrão | `firefox`, `epiphany`, 4 `webapp-*.desktop` removidos e `angelfish` ocultado | **`chromium 159`** (`chromium-mobile`, Wayland + toque + escala `1.2` = `450px` mobile) |
| Gravador de voz | — | Mantido **`krecorder`** (Kirigami moderno, melhor que `gnome-sound-recorder-42` GTK3) |

**Atalhos duplicados ocultados** (`NoDisplay=true` em `~/.local/share/applications/`):
- `org.gnome.Settings.desktop`
- `mobi.phosh.MobileSettings*.desktop`

---

## 4. Ajustes Gerais de Toque, Tema e Limpeza

- **Teclado virtual:** `kwinrc` corrigido de Maliit (inexistente) para `/usr/share/applications/org.kde.plasma.keyboard.desktop`.
- **Toque único:** `SingleClick=true` (KDE) e `click-policy='single'` (Nautilus).
- **Tema escuro e legibilidade:** `prefer-dark`, ícones `breeze-dark`, `Noto Sans 12`, `overlay-scrolling=1` (GTK3/GTK4/gsettings), hot corners desativados.
- **Unidades falhando mascaradas:** `plasma-gmenudbusmenuproxy` e `plasma-xembedsniproxy` (proxies X11 desnecessários no Wayland) -> **`0` unidades com falha**.
- **Espaço em disco:** `journald` limitado a `100M` (`/etc/systemd/journald.conf.d/size.conf`), liberando ~700 MB (`/` em `9.6G / 108.1G`, `9%`).
- **Helper de `.deb` ARM64:** `/usr/local/bin/install-arm64-deb` (usa container Podman Debian ARM64 `apps-box` com Wayland/PipeWire).
- **Mornye (`com.zarz.mornye`):** override Flatpak com `filesystems=xdg-download;` e `GTK_USE_PORTAL=1`. Todas as 9 extensões oficiais `.sflx` salvas em `~/Downloads/Mornye-Extensions/`.
