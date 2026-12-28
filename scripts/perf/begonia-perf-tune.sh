#!/bin/sh
# 1) Reduce bmi120 sampling from 100Hz (~1200 SPI IRQs/s on CPU0) to 12.5Hz/25Hz
for d in /sys/bus/iio/devices/iio:device*; do
    [ "$(cat "$d/name" 2>/dev/null)" = "bmi120" ] || continue
    [ -f "$d/in_accel_sampling_frequency" ] && echo 12.5 > "$d/in_accel_sampling_frequency" 2>/dev/null || true
    [ -f "$d/in_anglvel_sampling_frequency" ] && echo 25 > "$d/in_anglvel_sampling_frequency" 2>/dev/null || true
done
# 2) Snappy schedutil response on both clusters (keeps idle cool while boosting instantly)
for p in /sys/devices/system/cpu/cpufreq/policy*; do
    [ -f "$p/scaling_governor" ] && echo schedutil > "$p/scaling_governor" 2>/dev/null || true
    [ -f "$p/schedutil/rate_limit_us" ] && echo 500 > "$p/schedutil/rate_limit_us" 2>/dev/null || true
done
# Raise min freq floor slightly so UI interactions never stall ramping from deep idle
[ -f /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq ] && echo 1000000 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq 2>/dev/null || true
[ -f /sys/devices/system/cpu/cpufreq/policy6/scaling_min_freq ] && echo 1170000 > /sys/devices/system/cpu/cpufreq/policy6/scaling_min_freq 2>/dev/null || true
# 3) Keep Mali-G76 GPU responsive (floor at mid freq while still scaling to 900MHz)
if [ -f /sys/class/devfreq/13040000.gpu/min_freq ]; then
    MID="$(tr " " "\n" < /sys/class/devfreq/13040000.gpu/available_frequencies | sort -n | awk "NR==4{print}")"
    [ -n "$MID" ] && echo "$MID" > /sys/class/devfreq/13040000.gpu/min_freq 2>/dev/null || true
fi
exit 0
