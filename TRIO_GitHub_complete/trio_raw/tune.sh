#!/usr/bin/env bash
# sudo bash tune.sh ПОРТ CPU  — настройка стенда (до перезагрузки)
set -euo pipefail
[[ $# == 2 && $EUID == 0 ]] || { echo 'sudo bash tune.sh ПОРТ CPU'; exit 1; }
if=$1 cpu=$2
try() { "$@" >/dev/null 2>&1 || echo "не применено: $*"; }
try systemctl stop irqbalance
try sysctl -w kernel.sched_rt_runtime_us=-1
for g in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    [[ -e $g ]] && echo performance > "$g"
done
try ethtool -C "$if" rx-usecs 0
try ethtool -C "$if" tx-usecs 0
try ethtool --set-eee "$if" eee off
try ethtool -K "$if" gro off lro off
try ethtool -A "$if" rx off tx off
ip link set "$if" up
# прерывания сетевой карты — на любые ядра, кроме рабочего
other=0; [[ $cpu == 0 ]] && other=1
for irq in /sys/class/net/"$if"/device/msi_irqs/*; do
    [[ -e $irq ]] && try sh -c "echo $other > /proc/irq/${irq##*/}/smp_affinity_list"
done
sleep 5
