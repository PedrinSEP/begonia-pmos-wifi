# Mobile UX, `libadwaita` Apps & Android Back Gesture

> **Language:** [Português](MOBILE-UX-E-APPS.md) | **English**

Full summary of the mobile/touch audit applied on `pmos-begonia` to make the experience feel as close as possible to a factory smartphone.

---

## 1. Smart Animated Android Back Gesture (+ Haptics)

Replaced `lisgd` + ephemeral script (which destroyed its `uinput` device in 50 ms before KWin saw it) with a persistent 3-layer architecture:

1. **System daemon (`/etc/systemd/system/edge-back-gesture.service`):**
   - Runs `/usr/local/bin/edge-back-daemon.py` keeping a persistent `uinput` device (`begonia-edge-back`, `event4`) exposing `KEY_BACK`, `KEY_ESC`, `KEY_LEFTALT`, `KEY_LEFT`.
   - Exposes `/run/edge-back.fifo` (`0660 root:input`).
   - *Key fix:* `INPUT_EVENT_FMT` uses **signed** int `i` (not `I`) to correctly match `ABS_MT_TRACKING_ID = -1`.
2. **User animated overlay (`~/.config/systemd/user/android-back-gesture.service`):**
   - GTK4 + Cairo + `Gtk4LayerShell` (`LD_PRELOAD=/usr/lib/libgtk4-layer-shell.so.0`, `WAYLAND_DISPLAY=wayland-1`).
   - 60 fps click-through Android 13/14 curved pill/chevron + haptic feedback via `fbcli -E button-released`.
3. **KWin 6 Script (`begonia-back-ctx`):**
   - Located in `~/.local/share/kwin/scripts/begonia-back-ctx/`, enabled via `kwinrc [Plugins] begonia-back-ctxEnabled=true`.
   - Pushes `(class, caption, isDialog, isModal)` over DBus (`org.begonia.BackContext.Update`).
   - **Result:** automatically sends **`KEY_ESC`** on modals, dialogs, and file pickers, and **`KEY_BACK`** on normal apps/browsers!

> **Synced!** All three scripts above are version-controlled under [scripts/](../scripts/) (`edge-back/`, `kwin-begonia-back-ctx/`).

---

## 2. File Picker & Portals (Critical Fix)

- **Bug fixed:** `xdg-document-portal` deadlocked in `futex_do_wait`, breaking Mornye's `.sflx` file picker.
- **Solution:** installed **`xdg-desktop-portal-gnome` 51.0** and configured [configs/xdg-desktop-portal/portals.conf](../configs/xdg-desktop-portal/portals.conf) (also `kde-portals.conf`):
  ```ini
  [preferred]
  default=kde;gtk;
  org.freedesktop.impl.portal.FileChooser=gnome;gtk;kde;
  ```
- Verified post-reboot: `GetMountPoint` responds immediately with `('/run/user/10000/doc',)`.

---

## 3. App Swaps to Mobile-First `GTK4`/`libadwaita`

| Role | Removed / Hidden | Installed (Mobile-first) |
|---|---|---|
| Image viewer | `koko` | **`loupe`** (`GTK4`/`libadwaita`) |
| Clock / Alarms | `kclock` | **`gnome-clocks`** (`libadwaita`) |
| Weather | `kweather` | **`gnome-weather`** (`libadwaita`) |
| Calculator | `kalk` | **`gnome-calculator`** (`libadwaita`) |
| Calendar | `calindori` | **`gnome-calendar`** (`libadwaita`) |
| Resource monitor | `plasma-systemmonitor` | **`gnome-usage`** (`libadwaita`) |
| Music player | `elisa` (removed 36 desktop deps: VLC, JACK, `ffmpeg7`) | **`Mornye 5.6.1 aarch64`** Flatpak + 9 `.sflx` extensions |
| Default browser | `firefox`, `epiphany`, 4 `webapp-*.desktop` removed & `angelfish` hidden | **`chromium 159`** (`chromium-mobile`, Wayland + touch + `1.2` scale = `450px` mobile layout) |
| Voice recorder | — | Kept **`krecorder`** (modern Kirigami, better than GTK3 `gnome-sound-recorder-42`) |

**Hidden duplicate launchers** (`NoDisplay=true` in `~/.local/share/applications/`):
- `org.gnome.Settings.desktop`
- `mobi.phosh.MobileSettings*.desktop`

---

## 4. General Touch, Theme & Cleanup Tweaks

- **Virtual keyboard:** `kwinrc` fixed from non-existent Maliit to `/usr/share/applications/org.kde.plasma.keyboard.desktop`.
- **Single tap:** `SingleClick=true` (KDE) and `click-policy='single'` (Nautilus).
- **Dark theme & legibility:** `prefer-dark`, `breeze-dark` icons, `Noto Sans 12`, `overlay-scrolling=1` (GTK3/GTK4/gsettings), hot corners disabled.
- **Masked failing X11 proxies:** `plasma-gmenudbusmenuproxy` and `plasma-xembedsniproxy` -> **`0` failed units**.
- **Disk hygiene:** `journald` capped at `100M` (`/etc/systemd/journald.conf.d/size.conf`), freeing ~700 MB (`/` at `9.6G / 108.1G`, `9%`).
- **ARM64 `.deb` helper:** `/usr/local/bin/install-arm64-deb` (Debian ARM64 Podman container `apps-box` with Wayland/PipeWire).
- **Mornye (`com.zarz.mornye`):** Flatpak override `filesystems=xdg-download;` and `GTK_USE_PORTAL=1`. All 9 official `.sflx` extensions saved in `~/Downloads/Mornye-Extensions/`.
