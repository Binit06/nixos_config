#!/bin/sh
# usage: gpu.sh usage | gpu.sh temp
if command -v nvidia-smi >/dev/null 2>&1; then
  case "$1" in
    usage) nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits | tr -d ' ' ;;
    temp)  nvidia-smi --query-gpu=temperature.gpu --format=csv,noheader,nounits | tr -d ' ' ;;
  esac
else
  for d in /sys/class/drm/card*/device; do
    [ -r "$d/gpu_busy_percent" ] || continue
    case "$1" in
      usage) cat "$d/gpu_busy_percent" ;;
      temp)  echo $(( $(cat "$d"/hwmon/hwmon*/temp1_input | head -n1) / 1000 )) ;;
    esac
    break
  done
fi
