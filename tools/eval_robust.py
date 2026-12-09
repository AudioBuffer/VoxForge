import numpy as np, torch, soundfile as sf, librosa, glob, sys
sys.path.insert(0,'/root/workspace/VoxSynth/tools')
from pitch_train_real import Net
from build_real_f0 import feats, CENTER, SR, HOP, WIN

torch.set_num_threads(4)
ck=torch.load('/root/workspace/VoxSynth/models/f0net_real.pt',map_location='cpu',weights_only=False)
net=Net(); net.load_state_dict(ck['model']); net.eval()
files=sorted(glob.glob('/root/workspace/data/opencpop/*.wav'))[-4:]
rng=np.random.default_rng(0)
SEC=30

def degrade(y, snr=None, reverb=False):
    z=y.copy()
    if snr is not None:
        p=np.sqrt((z**2).mean()); z=(z+rng.standard_normal(len(z))*p/(10**(snr/20))).astype(np.float32)
    if reverb:
        ir=np.exp(-np.arange(int(0.3*SR))/(0.05*SR)).astype(np.float32); ir/=np.abs(ir).sum()
        z=np.convolve(z,ir)[:len(z)].astype(np.float32)
    return z

def model_acc(y, ref, v):
    T=len(ref); X=feats(y[:T*HOP]).unsqueeze(0)
    with torch.no_grad(): o=net(X)
    pb=o[...,:len(CENTER)].argmax(-1)[0].numpy(); pv=torch.sigmoid(o[...,len(CENTER)])[0].numpy()>0.5
    k=min(len(ref),len(pb)); hz=CENTER[pb[:k]]; m=v[:k]&pv[:k]
    if not m.any(): return None
    return (1200*np.abs(np.log2(hz[m]/ref[:k][m]))<50).mean()

def yin_acc(y, ref, v):
    f=librosa.yin(y,fmin=55,fmax=1200,sr=SR,frame_length=WIN,hop_length=HOP)
    k=min(len(ref),len(f)); m=v[:k]
    if not m.any(): return None
    return (1200*np.abs(np.log2(np.clip(f[:k],55,1200)[m]/ref[:k][m]))<50).mean()

M={'干净':[],'SNR20':[],'SNR10':[],'SNR5':[],'混响':[]}
Y={k:[] for k in M}
for p in files:
    y,sr=sf.read(p,dtype='float32')
    if y.ndim>1: y=y.mean(1)
    y=librosa.resample(y,orig_sr=sr,target_sr=SR)[:SEC*SR]
    ref=librosa.yin(y,fmin=55,fmax=1200,sr=SR,frame_length=WIN,hop_length=HOP)
    rms=librosa.feature.rms(y=y,frame_length=WIN,hop_length=HOP)[0]
    n=min(len(ref),len(rms)); ref=ref[:n]; v=rms[:n]>max(1e-3,np.percentile(rms[:n],25))
    for tag,kw in [('干净',{}),('SNR20',{'snr':20}),('SNR10',{'snr':10}),('SNR5',{'snr':5}),('混响',{'reverb':True})]:
        z=degrade(y,**kw)
        a=model_acc(z,ref,v); b=yin_acc(z,ref,v)
        if a is not None: M[tag].append(a)
        if b is not None: Y[tag].append(b)
print(f"{'场景':6s} {'模型':>8s} {'YIN':>8s}")
for k in M:
    print(f"{k:6s} {np.mean(M[k])*100:7.1f}% {np.mean(Y[k])*100:7.1f}%")
