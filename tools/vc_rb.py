#!/usr/bin/env python3
"""rubberband 两段式共振峰变换（只改音色，不改音高）

先 +S 半音并保留共振峰，再 -S 半音不保留 → 净音高不变，共振峰移动。
用法: vc_rb.py in.wav out.wav male|female|child [seconds]
"""
import sys, subprocess, numpy as np, soundfile as sf, librosa
sys.path.insert(0, __import__('os').path.dirname(__file__))
from vc_env2 import measure_source, TARGETS

def main():
    src, dst = sys.argv[1], sys.argv[2]
    voice = sys.argv[3] if len(sys.argv) > 3 else "male"
    secs = float(sys.argv[4]) if len(sys.argv) > 4 else 20.0

    y, sr = sf.read(src, dtype="float32")
    if y.ndim > 1: y = y.mean(1)
    y = y[:int(sr*secs)]
    sf.write("/tmp/rb_in.wav", y, sr)

    s = measure_source(librosa.resample(y, orig_sr=sr, target_sr=22050))
    t = TARGETS.get(voice, TARGETS["male"])
    ratios = [ti/si for ti, si in zip(t, s)]
    geo = float(np.exp(np.mean(np.log(ratios))))
    st = -12.0*np.log2(geo)          # 共振峰需要下移的半音数
    print("源 %.0f/%.0f/%.0f  目标 %.0f/%.0f/%.0f  比例 %.2f → %+.1f 半音"
          % (*s, *t, geo, st))

    subprocess.run(["rubberband", "-p", f"{st:.3f}", "--formant", "/tmp/rb_in.wav", "/tmp/rb_a.wav"],
                   check=True, capture_output=True)
    subprocess.run(["rubberband", "-p", f"{-st:.3f}", "/tmp/rb_a.wav", dst],
                   check=True, capture_output=True)
    info = sf.info(dst)
    print(f"{info.duration:.1f}s -> {dst}")

main()
