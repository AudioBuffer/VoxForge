#!/usr/bin/env python3
"""分段共振峰映射变声：按 F1/F2/F3 分别映射，不整体缩放
用法: vc_proto3.py <in> <out> s1 s2 s3 [seconds]
"""
import sys, numpy as np, soundfile as sf, librosa

N_FFT=2048; HOP=256

def env_of(S, order=72):
    logm=np.log(np.abs(S)+1e-8)
    cep=np.fft.rfft(logm,axis=0).real[:order]
    full=np.zeros_like(logm); full[:order]=cep
    return np.exp(np.fft.irfft(full,n=logm.shape[0]*2-2,axis=0)[:logm.shape[0]])

def pick_formants(env, sr, n=3):
    """在对数包络上找峰"""
    e=np.log(env+1e-9)
    # 平滑
    k=9; kern=np.ones(k)/k
    e=np.apply_along_axis(lambda c: np.convolve(c,kern,mode='same'), 0, e)
    freqs=librosa.fft_frequencies(sr=sr,n_fft=N_FFT)
    out=[]
    for t in range(e.shape[1]):
        col=e[:,t]
        idx=[]
        for i in range(2, len(col)-2):
            if 150 < freqs[i] < 4500 and col[i]>col[i-1] and col[i]>=col[i+1]:
                idx.append(i)
        # 取最低的三个显著峰
        idx=sorted(idx, key=lambda i: freqs[i])[:n]
        while len(idx)<n: idx.append(idx[-1] if idx else 20)
        out.append([float(freqs[i]) for i in idx])
    return np.array(out)  # [T, n]

def main():
    src,dst=sys.argv[1],sys.argv[2]
    s=[float(x) for x in sys.argv[3:6]]
    sec=float(sys.argv[6]) if len(sys.argv)>6 else 3.0
    y,sr=sf.read(src,dtype='float32')
    if y.ndim>1: y=y.mean(1)
    y=y[:int(sr*sec)]
    S=librosa.stft(y,n_fft=N_FFT,hop_length=HOP)
    mag=np.abs(S); ph=np.angle(S)
    env=env_of(S)
    F=pick_formants(env,sr)           # [T,3]
    freqs=librosa.fft_frequencies(sr=sr,n_fft=N_FFT)
    nyq=freqs[-1]
    out=np.empty_like(mag)
    for t in range(mag.shape[1]):
        f1,f2,f3=F[t]
        if not (f1<f2<f3): 
            out[:,t]=mag[:,t]; continue
        src_pts=np.array([0,f1,f2,f3,min(f3*1.6,nyq),nyq])
        dst_pts=np.array([0,f1*s[0],f2*s[1],f3*s[2],min(f3*s[2]*1.6,nyq),nyq])
        # 目标频率 -> 源频率（逆映射）
        inv=np.interp(freqs,dst_pts,src_pts)
        newenv=np.interp(inv,freqs,env[:,t],left=env[0,t],right=env[-1,t])
        out[:,t]=mag[:,t]/(env[:,t]+1e-8)*newenv
    y2=librosa.istft(out*np.exp(1j*ph),hop_length=HOP,length=len(y)).astype(np.float32)
    y2=y2/max(1e-6,np.abs(y2).max())*0.9
    sf.write(dst,y2,sr)
    print(f"{len(y2)/sr:.1f}s  映射 F1×{s[0]} F2×{s[1]} F3×{s[2]}")

if __name__ == "__main__":
    main()
