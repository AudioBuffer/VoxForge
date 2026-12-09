#!/usr/bin/env python3
"""谱包络变声原型：STFT → 平滑包络 → 频率轴拉伸 → 还原

用法: vc_proto.py <in.wav> <out.wav> [formant_scale] [semitones]
"""
import sys, numpy as np, soundfile as sf

SR = 16000
N_FFT = 1024
HOP = 160
NFREQ = N_FFT//2 + 1

def smooth_envelope(mag, order=28):
    """倒谱平滑求谱包络"""
    logm = np.log(mag + 1e-8)
    cep = np.fft.rfft(logm, axis=0).real[:order]
    full = np.zeros_like(logm)
    full[:order] = cep
    env = np.fft.irfft(full, n=mag.shape[0] * 2 - 2, axis=0)[:mag.shape[0]]
    return np.exp(env)

def warp_env(env, scale):
    freqs = np.arange(env.shape[0])
    src = freqs / scale
    out = np.empty_like(env)
    for t in range(env.shape[1]):
        out[:, t] = np.interp(src, freqs, env[:, t], left=env[0, t], right=env[-1, t])
    return out

def main():
    src, dst = sys.argv[1], sys.argv[2]
    scale = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0

    y, sr = sf.read(src, dtype="float32")
    if y.ndim > 1: y = y.mean(1)
    if sr != SR:
        import librosa; y = librosa.resample(y, orig_sr=sr, target_sr=SR)
    # 只处理前 20 秒，方便快速验证
    y = y[:SR*20]
    import librosa
    S = librosa.stft(y, n_fft=N_FFT, hop_length=HOP)
    mag = np.abs(S); ph = np.angle(S)
    env = smooth_envelope(mag)
    env2 = warp_env(env, scale)
    mag2 = mag / (env + 1e-8) * env2
    out = librosa.istft(mag2 * np.exp(1j*ph), hop_length=HOP, length=len(y))
    out = out.astype(np.float32)
    out = out / max(1e-6, np.abs(out).max()) * 0.9
    sfo = SR
    sf.write(dst, out, sfo)
    print(f"{len(out)/sfo:.1f}s 共振峰×{scale}")

main()
