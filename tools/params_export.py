#!/usr/bin/env python3
"""导出逐帧音高+共振峰参数（CSV），供 kt_vc 合成"""
import sys, numpy as np, soundfile as sf, librosa
from scipy.linalg import solve_toeplitz

SR = 22050
HOP = 110          # 5ms
WIN = 1024
ORDER = 20

def lpc_formants(frame, sr=SR, order=ORDER):
    f = frame * np.hanning(len(frame))
    f = np.append(f[0], f[1:] - 0.63 * f[:-1])
    r = np.correlate(f, f, 'full')[len(f)-1:]
    if r[0] < 1e-9: return []
    try:
        a = solve_toeplitz(r[:order], -r[1:order+1])
    except Exception:
        return []
    roots = np.roots(np.concatenate([[1.0], a]))
    roots = roots[np.imag(roots) > 0]
    if len(roots) == 0: return []
    freqs = np.angle(roots) * sr / (2*np.pi)
    bws = -np.log(np.abs(roots)) * sr / np.pi
    out = []
    for i in np.argsort(freqs):
        if 90 < freqs[i] < sr/2 - 300 and 30 < bws[i] < 800:
            out.append((float(freqs[i]), float(bws[i])))
    return out[:5]

def main():
    src, dst = sys.argv[1], sys.argv[2]
    y, sr = sf.read(src, dtype='float32')
    if y.ndim > 1: y = y.mean(1)
    y = librosa.resample(y, orig_sr=sr, target_sr=SR)
    f0 = librosa.yin(y, fmin=55, fmax=1200, sr=SR, frame_length=2048, hop_length=HOP)
    rms = librosa.feature.rms(y=y, frame_length=WIN, hop_length=HOP)[0]
    n = min(len(f0), len(rms))
    lines = []
    for i in range(n):
        s = i*HOP
        seg = y[s:s+WIN]
        if len(seg) < WIN: seg = np.pad(seg, (0, WIN-len(seg)))
        fm = lpc_formants(seg)
        while len(fm) < 5: fm.append((0,0))
        e = float(rms[i])
        lines.append(f"{i*5} {f0[i]:.2f} " + " ".join(
            f"{fm[k][0]:.1f} {fm[k][1]:.1f}" for k in range(5)) + f" {e:.5f}")
    open(dst, 'w').write("\n".join(lines))
    print(f"{n} 帧 -> {dst}")

main()
