#!/usr/bin/env python3
"""相对变声：测源声道 → 映射到目标声道（按共振峰锚点分段）

用法: vc_env2.py in.wav out.wav male|female|child [seconds]
"""
import sys, numpy as np, soundfile as sf, librosa
from scipy.linalg import solve_toeplitz

SR = 22050; N_FFT = 1024; HOP = 256; ORDER = 24
TARGETS = {
    "male":    [500, 1500, 2500],
    "female":  [620, 1750, 2900],
    "child":   [700, 2000, 3200],
    "neutral": [550, 1600, 2700],
}

def lpc_env(x, order=ORDER):
    w = x * np.hanning(len(x))
    r = np.correlate(w, w, 'full')[len(w)-1:]
    if r[0] < 1e-9: return None, None
    try:
        a = solve_toeplitz(r[:order], -r[1:order+1])
    except Exception:
        return None, None
    A = np.concatenate([[1.0], a])
    f = np.fft.rfft(A, N_FFT)
    return 1.0/np.maximum(np.abs(f), 1e-6), a

def formants_from_a(a, sr=SR):
    roots = np.roots(np.concatenate([[1.0], a]))
    roots = roots[np.imag(roots) > 0]
    if len(roots) == 0: return []
    fs = np.angle(roots)*sr/(2*np.pi)
    bs = -np.log(np.maximum(np.abs(roots), 1e-9))*sr/np.pi
    out = [(float(f), float(b)) for f, b in zip(fs, bs) if 90 < f < sr/2-200 and 20 < b < 1200]
    return sorted(out)

def measure_source(y):
    """估计源声道的中性 F1-F3（中位数）"""
    vals = [[], [], []]
    for pos in range(0, len(y)-N_FFT, HOP*4):
        seg = y[pos:pos+N_FFT]
        _, a = lpc_env(seg)
        if a is None: continue
        fm = formants_from_a(a)
        for k in range(min(3, len(fm))):
            vals[k].append(fm[k][0])
    return [float(np.median(v)) if v else t for v, t in zip(vals, TARGETS["male"])]

def warp_anchors(env, freqs, src_pts, dst_pts):
    """按锚点分段映射：目标频率 → 源频率"""
    src_pts = np.asarray(src_pts, float); dst_pts = np.asarray(dst_pts, float)
    src = np.interp(freqs, dst_pts, src_pts)
    return np.interp(src, freqs, env, left=env[0], right=env[-1])

def main():
    src, dst = sys.argv[1], sys.argv[2]
    voice = sys.argv[3] if len(sys.argv) > 3 else "female"
    secs = float(sys.argv[4]) if len(sys.argv) > 4 else 20.0
    tgt = TARGETS.get(voice, TARGETS["female"])

    y, sr = sf.read(src, dtype="float32")
    if y.ndim > 1: y = y.mean(1)
    y = librosa.resample(y, orig_sr=sr, target_sr=SR)[:int(SR*secs)]

    src_f = measure_source(y)
    print("源声道 F1-F3: %.0f %.0f %.0f" % tuple(src_f))
    print("目标声道     : %.0f %.0f %.0f" % tuple(tgt))

    S = librosa.stft(y, n_fft=N_FFT, hop_length=HOP)
    mag = np.abs(S); ph = np.angle(S)
    freqs = librosa.fft_frequencies(sr=SR, n_fft=N_FFT)
    nyq = freqs[-1]

    src_pts = [0] + src_f + [src_f[2]*1.4, nyq]
    dst_pts = [0] + tgt + [tgt[2]*1.4, nyq]
    dst_pts = [min(x, nyq) for x in dst_pts]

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
        newcol = mag[:, t] / np.maximum(env, 1e-6) * env2
        # 逐帧增益补偿：输出能量对齐输入，避免动态被压
        rin = np.sqrt(np.mean(mag[:, t]**2)) + 1e-9
        rout = np.sqrt(np.mean(newcol**2)) + 1e-9
        out[:, t] = newcol * (rin / rout)

    y2 = librosa.istft(out*np.exp(1j*ph), hop_length=HOP, length=len(y))
    y2 = y2/max(1e-6, np.abs(y2).max())*0.9
    sf.write(dst, y2.astype(np.float32), SR)
    print(f"{len(y2)/SR:.1f}s -> {dst}")

if __name__ == "__main__":
    main()
