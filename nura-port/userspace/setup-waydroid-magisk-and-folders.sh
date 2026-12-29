#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Stage Magisk v31.1+ into Waydroid /var/lib/waydroid/overlay (arm64, SELinux Disabled)
# and configure clean phone integration (media_rw gid 1023 shared folders, mainkeys=1, suspend=false).
set -euo pipefail

APK="${1:?Usage: $0 /path/to/Magisk-v31.1.apk [user]}"
TARGET_USER="${2:-user}"
OV="/var/lib/waydroid/overlay"
MDIR="$OV/system/etc/init/magisk"
XBIN="$OV/system/xbin"
DATA_MAGISK="/home/$TARGET_USER/.local/share/waydroid/data/adb/magisk"

waydroid session stop 2>/dev/null || true
systemctl stop waydroid-container.service || true

python3 - "$APK" "$OV" "$DATA_MAGISK" << 'PY'
import gzip, os, re, shutil, sys, zipfile
apk, ov, data_magisk = sys.argv[1:4]
mdir = os.path.join(ov, "system", "etc", "init", "magisk")
xbin = os.path.join(ov, "system", "xbin")
os.makedirs(mdir, exist_ok=True)
os.makedirs(xbin, exist_ok=True)
os.makedirs(data_magisk, exist_ok=True)

with zipfile.ZipFile(apk) as z:
    for name in z.namelist():
        if name.startswith("lib/arm64-v8a/lib") and name.endswith(".so"):
            short = re.sub(r"^lib(.*)\.so$", r"\1", os.path.basename(name))
            dst = os.path.join(mdir, short)
            with z.open(name) as src, open(dst, "wb") as out:
                shutil.copyfileobj(src, out)
            os.chmod(dst, 0o755)
            os.chown(dst, 0, 2000)
        elif name.startswith("assets/") and not name.endswith("/"):
            rel = name[len("assets/"):]
            dst = os.path.join(mdir, rel)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with z.open(name) as src, open(dst, "wb") as out:
                shutil.copyfileobj(src, out)
            os.chmod(dst, 0o755 if rel.endswith(".sh") else 0o644)
            os.chown(dst, 0, 2000)

shutil.copyfile(apk, os.path.join(mdir, "magisk.apk"))
os.chmod(os.path.join(mdir, "magisk.apk"), 0o644)
os.chown(os.path.join(mdir, "magisk.apk"), 0, 2000)
shutil.copytree(mdir, data_magisk, dirs_exist_ok=True)

for tool in ("su", "magisk", "resetprop"):
    link = os.path.join(xbin, tool)
    if os.path.lexists(link):
        os.unlink(link)
    os.symlink("/debug_ramdisk/" + tool, link)

orig_bootanim = """service bootanim /system/bin/bootanimation
    class core animation
    user graphics
    group graphics audio
    disabled
    oneshot
    ioprio rt 0
    task_profiles MaxPerformance
"""

magisk_rc = """
on post-fs-data
    mount tmpfs tmpfs /debug_ramdisk mode=0755
    copy /system/etc/init/magisk/magisk /debug_ramdisk/magisk
    chmod 0755 /debug_ramdisk/magisk
    symlink /debug_ramdisk/magisk /debug_ramdisk/su
    symlink /debug_ramdisk/magisk /debug_ramdisk/resetprop
    symlink /system/etc/init/magisk/magiskinit /debug_ramdisk/magiskinit
    mkdir /debug_ramdisk/.magisk 0755
    mkdir /debug_ramdisk/.magisk/device 0755
    mkdir /debug_ramdisk/.magisk/busybox 0755
    mkdir /debug_ramdisk/.magisk/mirror 0755
    mkdir /debug_ramdisk/.magisk/modules 0755
    mkdir /debug_ramdisk/.magisk/block 0755
    copy /system/etc/init/magisk/busybox /debug_ramdisk/.magisk/busybox/busybox
    chmod 0755 /debug_ramdisk/.magisk/busybox/busybox
    write /debug_ramdisk/.magisk/config "KEEPVERITY=true\\nKEEPFORCEENCRYPT=true\\nRECOVERYMODE=false\\n"
    mkdir /data/adb/magisk 0755

on property:sys.boot_completed=1
    exec_background - root root -- /debug_ramdisk/magisk --post-fs-data
    exec_background - root root -- /debug_ramdisk/magisk --service
    exec_background - root root -- /debug_ramdisk/magisk --boot-complete
"""

bootanim_rc = os.path.join(ov, "system", "etc", "init", "bootanim.rc")
with gzip.open(bootanim_rc + ".gz", "wb") as f:
    f.write(orig_bootanim.encode("utf-8"))
with open(bootanim_rc, "w") as f:
    f.write(orig_bootanim + magisk_rc)
os.chmod(bootanim_rc, 0o644)
os.chown(bootanim_rc, 0, 0)
PY

# Shared folders write access for both Linux user and Android media_rw (gid 1023)
groupadd -g 1023 -f media_rw
usermod -aG media_rw "$TARGET_USER"
for d in Downloads Pictures Music Documents; do
  mkdir -p "/home/$TARGET_USER/$d"
  chgrp -R 1023 "/home/$TARGET_USER/$d"
  chmod -R 2777 "/home/$TARGET_USER/$d"
done

systemctl start waydroid-container.service
echo "Done. Also apply inside running container: settings put global policy_control immersive.full=*; settings put global private_dns_mode off; settings put secure show_ime_with_hard_keyboard 1"
