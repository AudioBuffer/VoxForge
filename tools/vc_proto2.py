#!/usr/bin/env python3
"""变声 v2：包络位移 + 倾斜 + 可选变调"""
import sys, numpy as np, soundfile as sf, librosa

N_FFT=2048; HOP=256

def smooth_env(mag, order=32):
    logm=np.log(mag+1e-8)
    cep=np.fft.rfft(logm,axis=0).real[:order]
    full=np.zeros_like(logm); full[:order]=cep
    env=np.fft.irfft(full,n=mag.shape[0]*2-2,axis=0)[:mag.shape[0]]
    return np.exp(env)

def warp(env, scale):
    n=env.shape[0]; src=np.arange(n)/scale
    out=np.empty_like(env)
    x=np.arange(n)
    for t in range(env.shape[1]):
        out[:,t]=np.interp(src,x,env[:,t],left=env[0,t],right=env[-1,t])
    return out

def main():
    src,dst=sys.argv[1],sys.argv[2]
    scale=float(sys.argv[3]); tilt=float(sys.argv[4]); semi=float(sys.argv[5])
    y,sr=sf.read(src,dtype='float32')
    if y.ndim>1: y=y.mean(1)
    y=y[:sr*20]
    S=librosa.stft(y,n_fft=N_FFT,hop_length=HOP)
    mag=np.abs(S); ph=np.angle(S)
    env=smooth_env(mag); env2=warp(env,scale)
    # 频谱倾斜：dB/octave
    freqs=np.maximum(librosa.fft_frequencies(sr=sr,n_fft=N_FFT),1.0)
    tilt_curve=(freqs/1000.0)**(tilt/6.0)
    mag2=mag/(env+1e-8)*env2*tilt_curve[:,None]
    y2=librosa.istft(mag2*np.exp(1j*ph),hop_length=HOP,length=len(y)).astype(np.float32)
    if abs(semi)>0.01:
        y2=librosa.effects.pitch_shift(y2,sr=sr,n_steps=semi)
    y2=y2/max(1e-6,np.abs(y2).max())*0.9
    sf.write(dst,y2,sr)
    print(f"{len(y2)/sr:.1f}s scale={scale} tilt={tilt}dB/oct semi={semi}")

main()
