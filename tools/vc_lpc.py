#!/usr/bin/env python3
"""LPC 参数化变声原型：分析 F0/共振峰 → 用级联共振峰重合成

用法: vc_lpc.py <in.wav> <out.wav> [formant_scale] [pitch_shift_semi]
"""
import sys, numpy as np, soundfile as sf, librosa
from scipy.signal import lfilter, find_peaks

SR = 16000
HOP = 160          # 10ms
WIN = 512
ORDER = 12

def formants_lpc(frame, sr=SR):
    """返回 [(freq, bw)] 最多 4 个"""
    f = frame * np.hanning(len(frame))
    f = np.append(f[0], f[1:] - 0.63 * f[:-1])   # 预加重
    r = np.correlate(f, f, 'full')[len(f)-1:]
    if r[0] <= 1e-9: return []
    from scipy.linalg import solve_toeplitz
    a = solve_toeplitz(r[:ORDER], -r[1:ORDER+1])
    roots = np.roots(np.concatenate([[1], a]))
    roots = roots[np.imag(roots) > 0]
    freqs = np.angle(roots) * sr / (2*np.pi)
    bws = -np.log(np.abs(roots)) * sr / np.pi
    idx = np.argsort(freqs)
    out = []
    for i in idx:
        if 90 < freqs[i] < sr/2 - 200 and bws[i] < 700:
            out.append((float(freqs[i]), float(max(40, bws[i]))))
    return out[:4]

def resonator(f, bw, sr=SR):
    """二阶谐振器系数"""
    r = np.exp(-np.pi * bw / sr)
    th = 2*np.pi*f/sr
    a1 = -2*r*np.cos(th); a2 = r*r
    return [1 - r], [1.0, a1, a2]

def synth_formants(formant_track, f0_track, sr=SR, hop=HOP, win=WIN):
    n = int(len(f0_track) * hop)
    out = np.zeros(n, np.float32)
    phase = 0.0
    for i, (fm, f0) in enumerate(zip(formant_track, f0_track)):
        if f0 <= 0 or not fm:
            continue
        seg_n = hop
        t = np.arange(seg_n)
        phase_arr = phase + 2*np.pi*f0*t/sr
        phase = phase_arr[-1] % (2*np.pi)
        # 声门脉冲：两周期锯齿近似
        pulse = np.diff(np.sign(np.sin(phase_arr))).clip(0) * 1.0
        x = pulse.astype(np.float32)
        for (f, bw) in fm[:3]:
            b, a = resonator(f, bw, sr)
            x = lfilter(b, a, x)
        seg = np.zeros(hop, np.float32)
        seg[:min(hop,len(x))] = x[:hop]
        out[i*hop:(i+1)*hop] = seg
    return out

def main():
    if len(sys.argv) < 3:
        print("用法: vc_lpc.py <in.wav> <out.wav> [formant_scale] [semitones]"); return
    src, dst = sys.argv[1], sys.argv[2]
    fs = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
    semi = float(sys.argv[4]) if len(sys.argv) > 4 else 0.0

    y, sr = sf.read(src, dtype="float32")
    if y.ndim > 1: y = y.mean(1)
    y = librosa.resample(y, orig_sr=sr, target_sr=SR)
    n_frames = max(1, (len(y) - WIN) // HOP)
    f0 = librosa.yin(y, fmin=55, fmax=1200, sr=SR, frame_length=1024, hop_length=HOP)
    rms = librosa.feature.rms(y=y, frame_length=WIN, hop_length=HOP)[0]
    ftrack = []
    for i in range(n_frames):
        s = i*HOP
        fr = formants_lpc(y[s:s+WIN])
        if fr:
            ftrack.append([(f*fs, bw) for f, bw in fr])
        else:
            ftrack.append([])
    f0t = f0[:n_frames] * (2**(semi/12))
    f0t = np.where(rms[:len(f0t)] > max(1e-3, rms.mean()*0.25), f0t, 0)
    out = synth_formants(ftrack, f0t)
    out = librosa.resample(out, orig_sr=SR, target_sr=sr)
    out = out / max(1e-6, np.abs(out).max()) * 0.9
    sf.write(dst, out, sr)
    print(f"{len(out)/sr:.1f}s  共振峰 ×{fs}  音高 {semi:+.0f} 半音")

main()
