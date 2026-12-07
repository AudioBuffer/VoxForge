#!/usr/bin/env python3
"""进化策略（ES）优化全局音色参数

奖励：渲染结果与真实音频的梅尔余弦相似度（经过 KLATT 非线性，不可微）

被优化的 3 个参数：
  formant_scale  0.7 ~ 1.5
  tilt_db        2 ~ 16
  open_q         0.22 ~ 0.72

用法: es_timbre.py <音频> <对齐.json> [代数=15] [种群=12]
"""
import json
import subprocess
import sys

import numpy as np
import soundfile as sf
import librosa

SR, NFFT, HOP, MELS = 44100, 2048, 512, 128
KT_DSL = "/tmp/kt_dsl"
INIT = ["zh", "ch", "sh", "b", "p", "m", "f", "d", "t", "n", "l",
        "g", "k", "h", "j", "q", "x", "r", "z", "c", "s"]
BOUNDS = np.array([[0.70, 1.50], [2.0, 16.0], [0.22, 0.72]])


def split_syl(py):
    for ini in INIT:
        if py.startswith(ini) and len(py) > len(ini):
            return ini, py[len(ini):]
    return "", py


def build_dsl(items):
    lines = ["{", "[synthesizer_start]", "[歌词,歌词音素切分,发音时长,发音位置,特殊参数]"]
    for it in items:
        ini, fin = split_syl(it["pinyin"])
        ph = f"{ini}/{fin}" if ini else fin
        dur = max(30, int((it["end"] - it["start"]) * 1000))
        lines.append(f"[{it['pinyin']},{ph},{dur},{int(it['start']*1000)},NaN]")
    lines += ["[synthesizer_end]", "}"]
    return "\n".join(lines)


def logmel(y):
    m = librosa.feature.melspectrogram(y=y, sr=SR, n_fft=NFFT, hop_length=HOP,
                                       win_length=NFFT, n_mels=MELS, fmin=40,
                                       fmax=16000, htk=False, center=True, power=2.0)
    return np.log(np.maximum(m, 1e-5)).T


def cos_sim(a, b):
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    a = a - a.mean(1, keepdims=True)
    b = b - b.mean(1, keepdims=True)
    num = (a * b).sum()
    den = np.sqrt((a * a).sum() * (b * b).sum()) + 1e-9
    return float(num / den)


def main():
    wav, aj = sys.argv[1], sys.argv[2]
    gens = int(sys.argv[3]) if len(sys.argv) > 3 else 15
    pop = int(sys.argv[4]) if len(sys.argv) > 4 else 12

    y, sr = sf.read(wav, dtype="float32")
    if y.ndim > 1:
        y = y.mean(1)
    if sr != SR:
        y = librosa.resample(y, orig_sr=sr, target_sr=SR)
    target = logmel(y)
    items = json.load(open(aj, encoding="utf-8"))
    open("/tmp/_es.dsl", "w", encoding="utf-8").write(build_dsl(items))
    print(f"目标 {len(target)} 帧，音节 {len(items)}", flush=True)

    rng = np.random.default_rng(0)
    mean = np.array([1.00, 8.0, 0.40])
    std = np.array([0.25, 3.5, 0.12])
    best = (None, -9.9)

    for g in range(gens):
        cands = np.clip(mean + std * rng.standard_normal((pop, 3)),
                        BOUNDS[:, 0], BOUNDS[:, 1])
        rew = []
        for c in cands:
            subprocess.run([KT_DSL, "/tmp/_es.dsl", "/tmp/_es.wav", "female",
                            f"{c[0]:.3f}", f"{c[1]:.2f}", f"{c[2]:.3f}"],
                           check=False, capture_output=True)
            try:
                r, _ = sf.read("/tmp/_es.wav", dtype="float32")
            except Exception:
                rew.append(-1.0)
                continue
            rew.append(cos_sim(logmel(r), target))
        rew = np.array(rew)
        elite = cands[np.argsort(-rew)[: max(2, pop // 3)]]
        mean = elite.mean(0)
        std = np.maximum(elite.std(0), 0.02)
        if rew.max() > best[1]:
            best = (cands[int(rew.argmax())].copy(), float(rew.max()))
        print(f"gen {g+1:2d}/{gens}  best {rew.max():.4f}  mean {rew.mean():.4f}  "
              f"全局最优 {best[1]:.4f}  参数 {np.round(mean,3)}", flush=True)

    print(f"\n最优参数: formant={best[0][0]:.3f} tilt={best[0][1]:.2f} open={best[0][2]:.3f}"
          f"  相似度 {best[1]:.4f}", flush=True)


if __name__ == "__main__":
    main()
