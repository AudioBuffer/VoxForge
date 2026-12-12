#!/usr/bin/env python3
"""变声：音高 + 共振峰联动（避免 F1 贴近 F0 造成挤压感）

用法: vc_full.py in.wav out.wav male|female|child [seconds]
"""
import sys, numpy as np, soundfile as sf, librosa
from scipy.linalg import solve_toeplitz
sys.path.insert(0, __import__('os').path.dirname(__file__))
from vc_env2 import measure_source, TARGETS, lpc_env, warp_anchors
from wsola import pitch_shift  # 时域；若时间对齐异常可切回 librosa

SR = 22050; N_FFT = 1024; HOP = 256

def median_f0(y):
    f0, vflag, _ = librosa.pyin(y, fmin=70, fmax=500, sr=SR,
                                frame_length=2048, hop_length=HOP)
    f0 = f0[~np.isnan(f0)]
    return float(np.median(f0)) if len(f0) else 220.0

def convert(y, target_f, pitch_steps, src_f=None):
    if abs(pitch_steps) > 0.01:
        y = pitch_shift(y, pitch_steps, SR)
    S = librosa.stft(y, n_fft=N_FFT, hop_length=HOP)
    mag = np.abs(S); ph = np.angle(S)
    freqs = librosa.fft_frequencies(sr=SR, n_fft=N_FFT)
    nyq = freqs[-1]
    if src_f is None:
        src_f = measure_source(y)
    src_pts = [0] + src_f + [src_f[2]*1.4, nyq]
    dst_pts = [min(x, nyq) for x in [0] + target_f + [target_f[2]*1.4, nyq]]
    out = np.zeros_like(mag)
    for t in range(mag.shape[1]):
        start = t*HOP
        seg = np.zeros(N_FFT)
        n = min(N_FFT, len(y)-start)
        seg[:n] = y[start:start+n]
        env, _ = lpc_env(seg)
        if env is None:
            out[:, t] = mag[:, t]; continue
        env2 = warp_anchors(env, freqs, src_pts, dst_pts)
        col = mag[:, t]/np.maximum(env, 1e-6)*env2
        rin = np.sqrt(np.mean(mag[:, t]**2))
        if rin < 1e-3:                     # 静音/低能量帧直接透传，避免人为放噪声
            out[:, t] = mag[:, t]
            continue
        rout = np.sqrt(np.mean(col**2))+1e-12
        out[:, t] = col * (rin / rout)
    res = librosa.istft(out*np.exp(1j*ph), hop_length=HOP, length=len(y)).astype(np.float32)
    return res, measure_source(res)

def main():
    src, dst = sys.argv[1], sys.argv[2]
    voice = sys.argv[3] if len(sys.argv) > 3 else "male"
    secs = float(sys.argv[4]) if len(sys.argv) > 4 else 20.0
    tgt = TARGETS[voice]

    y, sr = sf.read(src, dtype="float32")
    if y.ndim > 1: y = y.mean(1)
    y = librosa.resample(y, orig_sr=sr, target_sr=SR)[:int(SR*secs)]

    f0_src = median_f0(y)
    s0 = measure_source(y)
    # 目标 F1 至少是目标 F0 的 1.6 倍，否则会有挤压感
    ratio = np.mean([t/s for t, s in zip(tgt, s0)])
    steps = 12*np.log2(ratio)                    # 共振峰目标对应的半音
    f0_tgt = f0_src * ratio
    if tgt[0] / f0_tgt < 1.6:
        f0_tgt = tgt[0] / 1.6
        steps = 12*np.log2(f0_tgt/f0_src)
    print("源 F0 %.0fHz F1-F3 %.0f/%.0f/%.0f" % (f0_src, *s0))
    print("目标 F0 %.0fHz  F1-F3 %.0f/%.0f/%.0f  音高 %+.1f 半音" % (f0_tgt, *tgt, steps))

    r = 2.0 ** (steps / 12.0)
    # 先按 1/r 预补偿目标，再变调：变调会把共振峰乘 r，正好落在目标上
    # 闭环标定：最多两轮，把实测共振峰拉到目标
    tgt_work = list(tgt)
    out, s1 = convert(y, tgt_work, 0.0, s0)
    # 阻尼校正，避免来回震荡
    corr = [(tw / max(1.0, sm)) ** 0.7 for tw, sm in zip(tgt, s1)]
    if max(abs(c - 1.0) for c in corr) > 0.05:
        tgt_work = [tw * (c / c0) for tw, c0, c in
                    zip(tgt_work, [1.0]*3, corr)]
        out, s1 = convert(y, tgt_work, 0.0, s0)
    import os
    if os.environ.get("VOX_DUMP_ENV"):
        sf.write("/tmp/env_stage.wav", out, SR)
    if abs(steps) > 0.01:
        out = librosa.effects.pitch_shift(out, sr=SR, n_steps=steps)
        s1 = [f * r for f in s1]
    # 长度对齐，防止变调后长度漂移
    if len(out) < len(y):
        out = np.pad(out, (0, len(y)-len(out)))
    else:
        out = out[:len(y)]
    rms = float(np.sqrt(np.mean(out.astype(np.float64)**2))) + 1e-9
    out = np.clip(out * (0.12 / rms), -0.95, 0.95)
    sf.write(dst, out.astype(np.float32), SR)
    print("输出 F1-F3 %.0f/%.0f/%.0f   F1/F0 %.2f" % (*s1, s1[0]/max(1.0, f0_tgt)))

if __name__ == "__main__":
    main()
