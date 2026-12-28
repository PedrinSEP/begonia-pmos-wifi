#!/bin/sh
# Mobile-tuned Chromium launcher for postmarketOS (xiaomi-begonia, 1080x2340 @ Scale 2 -> 540x1170 logical)
# Scale 0.81 (~667px CSS) matches the user's preferred 0.9 * 90% zoom as the native 100% baseline.
export PAN_MESA_DEBUG=noafbc
export MESA_NO_ERROR=1
export MOZ_ENABLE_WAYLAND=1
export ELECTRON_OZONE_PLATFORM_HINT=wayland

exec /usr/sbin/chromium-browser \
  --ozone-platform=wayland \
  --enable-wayland-ime \
  --wayland-text-input-version=3 \
  --enable-features=UseOzonePlatform,TouchpadOverscrollHistoryNavigation,OverscrollHistoryNavigation,SmoothScrolling \
  --touch-events=enabled \
  --enable-pinch \
  --force-device-scale-factor=0.81 \
  --enable-smooth-scrolling \
  --disable-gpu-sandbox \
  --password-store=basic \
  --no-default-browser-check \
  "$@"
