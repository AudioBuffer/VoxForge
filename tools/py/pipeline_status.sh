#!/bin/sh
# 数据管线状态巡检（只读）
# 输出：歌词数 / 残差数 / 可用内存 / 两个任务的运行状态
cd /root/workspace/VoxSynth 2>/dev/null || cd /root/workspace

lyr=$(ls /root/workspace/data/lyrics/*.txt 2>/dev/null | wc -l | tr -d ' ')
npz=$(ls /root/workspace/data/residual/*.npz 2>/dev/null | wc -l | tr -d ' ')
avail=$(awk '/MemAvailable/{printf "%d", $2/1024}' /proc/meminfo)

running() {
  # proot 里 pgrep 可能不可用，退回扫描 /proc
  if command -v pgrep >/dev/null 2>&1; then
    pgrep -f "$1" >/dev/null 2>&1 && return 0 || return 1
  fi
  for c in /proc/[0-9]*/cmdline; do
    [ -r "$c" ] || continue
    tr '\0' ' ' < "$c" 2>/dev/null | grep -q "$1" && return 0
  done
  return 1
}

t_state=idle
b_state=idle
running transcribe_all.py && t_state=running
running "vox_train.py build" && b_state=running

echo "lyrics=${lyr}/31 npz=${npz}/31 avail=${avail}MB transcribe=${t_state} build=${b_state}"
