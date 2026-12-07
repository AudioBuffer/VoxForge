#!/usr/bin/env python3
"""长笛环绕：声像绕头转圈（等功率 + ITD + 前后高频遮掩）

用法: orbit_flute.py <out.wav> [圈数=3] [每圈秒数=2.2]
"""
import subprocess, sys, numpy as np, soundfile as sf

SR = 44100
KT_SF2 = "/tmp/kt_sf2"
SF2 = "/storage/emulated/0/ 我的文件/TimGM6mb.sf2"
MELODY = ["C5","C5","G5","G5","A5","A5","G5","F5","F5","E5","E5","D5","D5","C5"]

def render_flute(step=0.26):
    total = int((len(MELODY) * step + 1.5) * SR)
    buf = np.zeros(total, np.float32)
    for i, n in enumerate(MELODY):
        p = "/tmp/orbit_note.wav"
        subprocess.run([KT_SF2, p, SF2, "73", f"{step:.3f}", n], capture_output=True)
        y, _ = sf.read(p, dtype="float32")
        y = y.mean(1) if y.ndim > 1 else y
        off = int(i * step * SR)
        e = min(total, off + len(y))
        buf[off:e] += y[:e - off]
    return buf

def orbit(x, turns=3.0, turn_sec=2.2):
    n = len(x)
    t = np.arange(n) / SR
    w = 2 * np.pi / turn_sec
    pan = np.sin(w * t)                 # -1..1 左右
    depth = np.cos(w * t)               # +1 后 .. -1 前
    a = (pan + 1) * 0.5
    gL = np.cos(a * np.pi / 2); gR = np.sin(a * np.pi / 2)

    # 前后：后方高频衰减（分段低通，按段更新系数）
    out = np.zeros((n, 2), np.float32)
    seg = 512
    lp = 0.0
    for s in range(0, n, seg):
        e = min(n, s + seg)
        back = (depth[s] + 1) * 0.5
        cut = 20000.0 * (0.22 ** back)
        alpha = 1 - np.exp(-2 * np.pi * cut / SR)
        idx = np.arange(s, e)
        for i in idx:
            lp += alpha * (x[i] - lp)
            v = lp
            out[i, 0] = v * gL[i]
            out[i, 1] = v * gR[i]
    # ITD：远侧加 0.4ms 延迟（用整段平移近似）
    d = int(0.0004 * SR)
    out[d:, 0] += out[:n - d, 0] * 0.25
    out[d:, 1] += out[:n - d, 1] * 0.25
    return out

if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "/sdcard/Download/DSH-Go/flute_orbit.wav"
    turns = float(sys.argv[2]) if len(sys.argv) > 2 else 3.0
    turn_sec = float(sys.argv[3]) if len(sys.argv) > 3 else 2.2
    x = render_flute()
    # 循环到足够长
    need = int(turns * turn_sec * SR)
    reps = max(1, int(np.ceil(need / len(x))))
    y = np.tile(x, reps)[:need + SR // 2]
    st = orbit(y, turns, turn_sec)
    st *= 0.9 / max(1e-6, np.abs(st).max())
    sf.write(out, st, SR)
    print(f"{out}  {len(st)/SR:.2f}s  {turns} 圈 / {turn_sec}s")
