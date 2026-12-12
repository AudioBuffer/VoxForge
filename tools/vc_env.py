#!/usr/bin/env python3
"""LPC 源-滤波器分解 + 包络变形变声（标准做法）

X(f) = 激励(f) × 包络(f)
    → 保留激励，替换包络为目标声道
用法: vc_env.py in.wav out.wav [scale] [seconds]
"""
import sys, numpy as np, soundfile as sf, librosa
from scipy.linalg import solve_toeplitz

SR = 22050
N_FFT = 1024
HOP = 256
ORDER = 24

def lpc_envelope(x, order=ORDER, n_fft=N_FFT, sr=SR):
    w = x * np.hanning(len(x))
    r = np.correlate(w, w, 'full')[len(w)-1:]
    if r[0] < 1e-9:
        return np.ones(n_fft//2+1)
    try:
        a = solve_toeplitz(r[:order], -r[1:order+1])
    except Exception:
        return np.ones(n_fft//2+1)
    A = np.concatenate([[1.0], a])
    f = np.fft.rfft(A, n_fft)
    return 1.0 / np.maximum(np.abs(f), 1e-6)

def warp_env(env, freqs, scale, f1_scale=None):
    """频率轴变形：f -> f/scale"""
    n = len(env)
    if f1_scale is not None:
        # F1 区域单独处理（低 800Hz）
        src = freqs.copy()
        src[freqs < 800] = freqs[freqs < 800] / f1_scale
        src[freqs >= 800] = freqs[freqs >= 800] / scale
    else:
        src = freqs / scale
    return np.interp(src, freqs, env, left=env[0], right=env[-1])

def main():
    src, dst = sys.argv[1], sys.argv[2]
    scale = float(sys.argv[3]) if len(sys.argv) > 3 else 1.2
    secs = float(sys.argv[4]) if len(sys.argv) > 4 else 20.0

    y, sr = sf.read(src, dtype='float32')
    if y.ndim > 1: y = y.mean(1)
    y = librosa.resample(y, orig_sr=sr, target_sr=SR)[:int(SR*secs)]

    S = librosa.stft(y, n_fft=N_FFT, hop_length=HOP)
    mag = np.abs(S)
    freqs = librosa.fft_frequencies(sr=SR, n_fft=N_FFT)
    out = np.zeros_like(mag)
    for t in range(mag.shape[1]):
        seg = np.zeros(N_FFT)
        start = t*HOP
        seg[:min(N_FFT, len(y)-start)] = y[start:start+min(N_FFT, len(y)-start)]
        env = lpc_envelope(seg)
        env2 = warp_env(env, freqs, scale, f1_scale=1.0 + (scale-1.0)*0.6)
        out[:, t] = mag[:, t] / np.maximum(env, 1e-6) * env2
    y2 = librosa.istft(out * np.exp(1j*np.angle(S)), hop_length=HOP, length=len(y))
    y2 = y2 / max(1e-6, np.abs(y2).max()) * 0.9
    sf.write(dst, y2.astype(np.float32), SR)
    print(f"{len(y2)/SR:.1f}s 包络×{scale}")

main()
