#!/bin/sh
# Mobile-first Chromium launcher for postmarketOS (xiaomi-begonia, 1080x2340 @ Scale 2)
export PAN_MESA_DEBUG=noafbc
export MESA_NO_ERROR=1
export MOZ_ENABLE_WAYLAND=1
export ELECTRON_OZONE_PLATFORM_HINT=wayland

exec /usr/sbin/chromium-browser \
  --ozone-platform=wayland \
  --enable-wayland-ime \
  --wayland-text-input-version=3 \
  --enable-features=UseOzonePlatform,TouchpadOverscrollHistoryNavigation,OverscrollHistoryNavigation,SmoothScrolling \
  --top-chrome-touch-ui \
  --touch-events=enabled \
  --enable-pinch \
  --force-device-scale-factor=1.2 \
  --enable-smooth-scrolling \
  --disable-gpu-sandbox \
  --password-store=basic \
  --no-default-browser-check \
  "$@"
