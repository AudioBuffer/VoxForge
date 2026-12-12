#!/usr/bin/env python3
"""变声：音高 + 共振峰联动（避免 F1 贴近 F0 造成挤压感）

用法: vc_full.py in.wav out.wav male|female|child [seconds]
"""
import sys, os, numpy as np, soundfile as sf, librosa
from scipy.linalg import solve_toeplitz
sys.path.insert(0, __import__('os').path.dirname(__file__))
from vc_env2 import measure_source, TARGETS, lpc_env, warp_anchors, formants_from_a
from wsola import pitch_shift  # 时域；若时间对齐异常可切回 librosa

SR = 22050; N_FFT = 1024; HOP = 256

def median_f0(y):
    f0, vflag, _ = librosa.pyin(y, fmin=70, fmax=500, sr=SR,
                                frame_length=2048, hop_length=HOP)
    f0 = f0[~np.isnan(f0)]
    return float(np.median(f0)) if len(f0) else 220.0

def convert(y, target_f, pitch_steps, src_f=None):
    if abs(pitch_steps) > 0.01:
        y = pitch_shift(y, pitch_steps, SR)      # 时域 WSOLA，避免相位声码器
    S = librosa.stft(y, n_fft=N_FFT, hop_length=HOP)
    mag = np.abs(S); ph = np.angle(S)
    freqs = librosa.fft_frequencies(sr=SR, n_fft=N_FFT)
    nyq = freqs[-1]
    if src_f is None:
        src_f = measure_source(y)      # 变调之后的源共振峰
    # 逐帧共振峰 + 中值滤波（抑制抖动），作为每帧锚点
    from scipy.signal import medfilt
    nF = mag.shape[1]
    track = np.zeros((3, nF), np.float32)
    for t in range(nF):
        st = t * HOP
        seg = np.zeros(N_FFT)
        n = min(N_FFT, len(y) - st)
        if n <= 0: continue
        seg[:n] = y[st:st+n]
        _, a = lpc_env(seg)
        fm = formants_from_a(a) if a is not None else []
        if len(fm) >= 3 and fm[0][0] < fm[1][0] < fm[2][0]:
            for k in range(3):
                track[k, t] = fm[k][0]
        else:
            track[:, t] = src_f
    for k in range(3):
        track[k] = medfilt(track[k], 31)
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
        f = [track[0, t], track[1, t], track[2, t]]
        sp = [0] + f + [min(f[2]*1.4, nyq), nyq] if f[0] < f[1] < f[2] else src_pts
        env2 = warp_anchors(env, freqs, sp, dst_pts)
        # 合成目标声道包络：在目标共振峰处放谐振峰，带宽按比例缩放
        tgt_env = np.ones_like(freqs)
        for k in range(3):
            bw = 90.0 + 60.0 * k
            tgt_env += (3.0 / (1 + ((freqs - dst_pts[1 + k]) / (bw * 1.6)) ** 2))
        mix = float(os.environ.get("VOX_MIX", "0.75"))
        env2 = np.exp((1 - mix) * np.log(np.maximum(env2, 1e-9)) + mix * np.log(tgt_env))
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
    out, s1 = convert(y, tgt, steps)
    import os
    if os.environ.get("VOX_DUMP_ENV"):
        sf.write("/tmp/env_stage.wav", out, SR)

    # 长度对齐，防止变调后长度漂移
    if len(out) < len(y):
        out = np.pad(out, (0, len(y)-len(out)))
    else:
        out = out[:len(y)]
    out = out / max(1e-6, np.abs(out).max()) * 0.9
    sf.write(dst, out.astype(np.float32), SR)
    print("输出 F1-F3 %.0f/%.0f/%.0f   F1/F0 %.2f" % (*s1, s1[0]/max(1.0, f0_tgt)))

if __name__ == "__main__":
    main()
