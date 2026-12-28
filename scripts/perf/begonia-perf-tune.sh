#!/bin/sh
# 1) Reduce bmi120 sampling from 100Hz (~1200 SPI IRQs/s on CPU0) to 12.5Hz/25Hz
for d in /sys/bus/iio/devices/iio:device*; do
    [ "$(cat "$d/name" 2>/dev/null)" = "bmi120" ] || continue
    [ -f "$d/in_accel_sampling_frequency" ] && echo 12.5 > "$d/in_accel_sampling_frequency" 2>/dev/null || true
    [ -f "$d/in_anglvel_sampling_frequency" ] && echo 25 > "$d/in_anglvel_sampling_frequency" 2>/dev/null || true
done
# 2) Balanced schedutil response on both clusters (idles at hardware minimums, ramps quickly under load)
for p in /sys/devices/system/cpu/cpufreq/policy*; do
    [ -f "$p/scaling_governor" ] && echo schedutil > "$p/scaling_governor" 2>/dev/null || true
    [ -f "$p/schedutil/rate_limit_us" ] && echo 2000 > "$p/schedutil/rate_limit_us" 2>/dev/null || true
done
# Hardware minimum clock floors so the SoC can idle cool and save battery
[ -f /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq ] && echo 500000 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq 2>/dev/null || true
[ -f /sys/devices/system/cpu/cpufreq/policy6/scaling_min_freq ] && echo 774000 > /sys/devices/system/cpu/cpufreq/policy6/scaling_min_freq 2>/dev/null || true
# 3) Mali-G76 GPU hardware minimum floor at 270MHz (scales up to 900MHz via simple_ondemand)
if [ -f /sys/class/devfreq/13040000.gpu/min_freq ]; then
    echo 270000000 > /sys/class/devfreq/13040000.gpu/min_freq 2>/dev/null || true
fi
exit 0
