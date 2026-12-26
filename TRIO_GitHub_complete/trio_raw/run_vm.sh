#!/usr/bin/env bash
# Usage: sudo ./run_vm.sh [seconds] [benchmark|diagnostic] [cpu1 cpu2 cpu3] [--full --capacity N]
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
ROOT=$PWD
seconds=${1:-600}; mode=${2:-benchmark}
cpu1=${3:-2}; cpu2=${4:-4}; cpu3=${5:-6}
extra=(); if (( $# > 5 )); then extra=("${@:6}"); fi
[[ $seconds =~ ^[0-9]+$ ]] && (( seconds>=1 && seconds<=3600 )) || { echo "bad seconds"; exit 2; }
[[ $mode == benchmark || $mode == diagnostic ]] || { echo "bad mode"; exit 2; }
[[ $EUID == 0 ]] || { echo 'Run with sudo'; exit 2; }
[[ -x $ROOT/trio ]] || { echo 'Run make first'; exit 2; }
for cpu in "$cpu1" "$cpu2" "$cpu3"; do [[ $cpu =~ ^(-1|[0-9]+)$ ]] || exit 2; done
if [[ $cpu1 != -1 || $cpu2 != -1 || $cpu3 != -1 ]]; then
    [[ $cpu1 != -1 && $cpu2 != -1 && $cpu3 != -1 ]] || { echo 'Use all RT or all -1'; exit 2; }
    [[ $cpu1 != "$cpu2" && $cpu1 != "$cpu3" && $cpu2 != "$cpu3" ]] || { echo 'Choose distinct CPUs'; exit 2; }
    for cpu in "$cpu1" "$cpu2" "$cpu3"; do taskset -c "$cpu" true || exit 2; done
    ulimit -l unlimited || { echo 'Cannot set unlimited memlock'; exit 2; }
fi
args=(); [[ $mode != diagnostic ]] || args+=(--diag)
tag="tv3$$"; bridge="${tag}b"
out="$ROOT/results/$(date +%Y%m%d_%H%M%S)_${mode}_${tag}"
mkdir -p "$out"; echo "Results: $out"
pids=(); created=(); links=(); made_bridge=0
cleanup() {
    for pid in "${pids[@]}"; do kill "$pid" 2>/dev/null || true; done
    for pid in "${pids[@]}"; do wait "$pid" 2>/dev/null || true; done
    for ns in "${created[@]}"; do ip netns del "$ns" 2>/dev/null || true; done
    for link in "${links[@]}"; do ip link del "$link" 2>/dev/null || true; done
    if (( made_bridge )); then ip link del "$bridge" 2>/dev/null || true; fi
}
trap cleanup EXIT
trap 'exit 130' INT TERM
ip link add "$bridge" type bridge mcast_snooping 0
made_bridge=1
ip link set "$bridge" up
for n in 1 2 3; do
    ns="${tag}n$n"; host="${tag}h$n"; peer="${tag}p$n"
    ip netns add "$ns"; created+=("$ns")
    ip link add "$host" type veth peer name "$peer"; links+=("$host")
    ip link set "$host" master "$bridge"
    ip link set "$host" up
    ip link set "$peer" netns "$ns"
    ip -n "$ns" link set "$peer" name eth0
    ip -n "$ns" link set eth0 address "02:54:52:49:4f:0$n"
    ip -n "$ns" link set eth0 up
    ip -n "$ns" link set lo up
done
cd "$out"
{
    uname -a; lscpu; cat /proc/cmdline; cat /proc/sys/kernel/sched_rt_runtime_us
    printf 'seconds=%s mode=%s cpus=%s,%s,%s\n' "$seconds" "$mode" "$cpu1" "$cpu2" "$cpu3"
} > environment.txt
sha256sum "$ROOT/trio.cpp" "$ROOT/trio" > build.txt
g++ --version >> build.txt
echo "${CXXFLAGS:--O3 -std=c++17}" >> build.txt
cat /sys/devices/system/clocksource/clocksource0/current_clocksource >> environment.txt
timeout_s=$((seconds+120))
for n in 2 3; do
    cpu="$cpu2"; [[ $n == 2 ]] || cpu="$cpu3"
    timeout -k 5s "${timeout_s}s" ip netns exec "${tag}n$n" "$ROOT/trio" "$n" eth0 "$cpu" "$seconds" >"node$n.log" 2>&1 &
    pids+=("$!")
done
timeout -k 5s "${timeout_s}s" ip netns exec "${tag}n1" "$ROOT/trio" 1 eth0 "$cpu1" "$seconds" >node1.log 2>&1 &
pids+=("$!")
set +e
wait "${pids[2]}"; rc1=$?
wait "${pids[0]}"; rc2=$?
wait "${pids[1]}"; rc3=$?
pids=()
printf 'node1=%s\nnode2=%s\nnode3=%s\n' "$rc1" "$rc2" "$rc3" | tee exit_codes.txt
cat node1.log
verify=0
echo "V1 original accounting only; not strict acceptance"
set -e
if (( rc1 || rc2 || rc3 || verify )); then echo "STAND RESULT=FAIL"; exit 1; fi
echo "STAND RESULT=PASS"
