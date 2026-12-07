#!/usr/bin/env python3
"""对齐结果 -> DSL -> 渲染我们的版本 -> 残差目标

用法: gen_residual2.py <音频.wav> <对齐.json> <输出.npz> [kt_dsl路径]
"""
import json
import subprocess
import sys
import numpy as np
import soundfile as sf
import librosa

SR = 44100
NFFT, HOP, MELS = 2048, 512, 128
KT_DSL = "/tmp/kt_dsl"

INITIALS = ["zh", "ch", "sh", "b", "p", "m", "f", "d", "t", "n", "l",
            "g", "k", "h", "j", "q", "x", "r", "z", "c", "s"]


def split_syl(py):
    for ini in INITIALS:
        if py.startswith(ini) and len(py) > len(ini):
            return ini, py[len(ini):]
    return "", py


def logmel(y):
    m = librosa.feature.melspectrogram(y=y, sr=SR, n_fft=NFFT, hop_length=HOP,
                                       win_length=NFFT, n_mels=MELS,
                                       fmin=40, fmax=16000, htk=False,
                                       center=True, power=2.0)
    return np.log(np.maximum(m, 1e-5)).T.astype(np.float32)


def main():
    wav_path, align_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    kt_dsl = sys.argv[4] if len(sys.argv) > 4 else KT_DSL

    y, sr = sf.read(wav_path, dtype="float32")
    if y.ndim > 1:
        y = y.mean(1)
    if sr != SR:
        y = librosa.resample(y, orig_sr=sr, target_sr=SR)
    total = len(y) / SR

    items = json.load(open(align_path, encoding="utf-8"))
    print(f"音节 {len(items)}  音频 {total:.1f}s", flush=True)

    # 1) 生成 DSL 歌词块
    lines = ["{", "[synthesizer_start]",
             "[歌词,歌词音素切分,发音时长,发音位置,特殊参数]"]
    for it in items:
        ini, fin = split_syl(it["pinyin"])
        ph = f"{ini}/{fin}" if ini else fin
        dur_ms = max(30, int((it["end"] - it["start"]) * 1000))
        pos_ms = int(it["start"] * 1000)
        lines.append(f"[{it['pinyin']},{ph},{dur_ms},{pos_ms},NaN]")
    lines.append("[synthesizer_end]")
    lines.append("}")

    # 2) F0 块（逐 50ms 采样一次，来自 YIN）
    f0, _, _ = librosa.pyin(y, fmin=80, fmax=800, sr=SR, frame_length=2048, hop_length=512)
    f0 = np.nan_to_num(f0.astype(np.float32))
    hop_ms = HOP / SR * 1000.0
    lines.append("{")
    lines.append("[F0_start]")
    step = 5
    for i in range(0, len(f0), step):
        hz = float(f0[i]) if f0[i] > 0 else 0.0
        if hz <= 0:
            continue
        ms = int(i * hop_ms)
        lines.append(f'["{ms},{ms/1000:.2f}","{int(step*hop_ms)},{step*hop_ms/1000:.2f}","{hz:.1f},{hz/1000:.3f}",NaN]')
    lines.append("[F0_end]")
    lines.append("}")

    dsl = "\n".join(lines)
    open("/tmp/_gen.dsl", "w", encoding="utf-8").write(dsl)

    # 3) 渲染
    subprocess.run([kt_dsl, "/tmp/_gen.dsl", "/tmp/_gen.wav", "female"], check=True)
    ours, _ = sf.read("/tmp/_gen.wav", dtype="float32")

    # 4) 残差
    m_real = logmel(y)
    m_ours = logmel(ours)
    n = min(len(m_real), len(m_ours))
    resid = (m_real[:n] - m_ours[:n]).astype(np.float32)
    np.savez_compressed(out_path, mel_in=m_ours[:n], residual=resid, f0=f0[:n])
    print(f"{out_path}  帧 {n}  残差 std {resid.std():.3f}", flush=True)
    print(f"（真实 {len(m_real)} 帧，我们 {len(m_ours)} 帧）", flush=True)


if __name__ == "__main__":
    main()
