#!/usr/bin/env python3
"""从真实清唱构建 F0 数据集（YIN 标签，60-1200Hz）"""
import os, glob, numpy as np, soundfile as sf, librosa, torch, torchaudio
from pathlib import Path

SR = 16000; HOP = 160; WIN = 1024; N_MEL = 64
SEG = 300               # 300 帧 = 3 秒
N_BINS = 180
F_LO, F_HI = 55.0, 1200.0
EDGES = np.exp(np.linspace(np.log(F_LO), np.log(F_HI), N_BINS+1))
CENTER = np.sqrt(EDGES[:-1]*EDGES[1:]).astype(np.float32)

def f0_to_bin(f):
    return np.clip(np.searchsorted(EDGES, f)-1, 0, N_BINS-1)

MEL = torchaudio.functional.melscale_fbanks(
    n_freqs=WIN//2+1, f_min=40, f_max=SR//2, n_mels=N_MEL, sample_rate=SR, norm="slaney")

def feats(y):
    x = torch.from_numpy(y.astype(np.float32))
    st = torch.stft(x, WIN, HOP, window=torch.hann_window(WIN), return_complex=True)
    sp = st.abs().pow(2)
    mm = (MEL.T @ sp).clamp_min(1e-10).log()
    mm = (mm - mm.mean())/(mm.std()+1e-5)
    return mm

def main():
    src = sorted(glob.glob("/root/workspace/data/opencpop/*.wav"))
    print(f"{len(src)} 首")
    out = Path("/root/workspace/VoxSynth/data/real_f0"); out.mkdir(parents=True, exist_ok=True)
    X, Y, V, S = [], [], [], []
    for i, p in enumerate(src):
        y, sr = sf.read(p, dtype="float32")
        if y.ndim > 1: y = y.mean(1)
        y16 = librosa.resample(y, orig_sr=sr, target_sr=SR)
        f0 = librosa.yin(y16, fmin=F_LO, fmax=F_HI, sr=SR, frame_length=WIN, hop_length=HOP)
        rms = librosa.feature.rms(y=y16, frame_length=WIN, hop_length=HOP)[0]
        n = min(len(f0), len(rms))
        f0, rms = f0[:n], rms[:n]
        v = (rms > max(1e-3, np.percentile(rms, 25))) & (f0 > F_LO) & (f0 < F_HI)
        # 切段
        for s in range(0, n - SEG, SEG//2):
            seg = y16[s*HOP:(s+SEG)*HOP]
            if len(seg) < SEG*HOP: break
            X.append(feats(seg)); Y.append(f0_to_bin(f0[s:s+SEG])); V.append(v[s:s+SEG].astype(np.float32))
            S.append(i)
        print(f"  {os.path.basename(p)} 段累计 {len(X)}", flush=True)
    X = torch.stack(X); Y = torch.from_numpy(np.stack(Y)).long(); V = torch.from_numpy(np.stack(V)); S = np.array(S)
    torch.save({"X": X, "Y": Y, "V": V, "song": S, "bins": CENTER}, out/"dataset.pt")
    print("总段数", len(X), "有声占比 %.1f%%" % (V.mean()*100))

main()
