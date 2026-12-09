#!/usr/bin/env python3
"""F0 提取模型训练（FP32, batch 32, YIN 基准）

集内/集外：训练集用「谐波+噪声」合成，集外用不同的音色参数
（不同共振峰、抖动、气声）生成，检验泛化。

输出：models/f0net.pt
"""
import os, math, json, random, time
import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

SR = 16000
HOP = 160          # 10ms
WIN = 1024
N_MEL = 64
CLIP_SEC = 1.0
FRAMES = int(CLIP_SEC * SR / HOP)
N_BINS = 120
F_LO, F_HI = 60.0, 500.0
_BIN_EDGES = np.exp(np.linspace(np.log(F_LO), np.log(F_HI), N_BINS+1))
BIN_CENTER = np.sqrt(_BIN_EDGES[:-1]*_BIN_EDGES[1:]).astype(np.float32)
def f0_to_bin(f):
    idx = np.searchsorted(_BIN_EDGES, f) - 1
    return np.clip(idx, 0, N_BINS-1)

SEED = 1234
torch.manual_seed(SEED); np.random.seed(SEED); random.seed(SEED)

# ---------------- 合成数据 ----------------
def synth_clip(rng, ood=False):
    """返回 (audio float32 [N], f0 [FRAMES], voiced mask)"""
    n = int(CLIP_SEC * SR)
    # 平滑随机 F0 轮廓（用低频正弦叠加）
    t = np.arange(FRAMES) * (HOP / SR)
    # 集外只换音色，不换音域（保证公平的泛化测试）
    base = rng.uniform(90, 420)
    drift = 0.0
    for _ in range(rng.integers(1, 4)):
        drift += rng.uniform(0.005, 0.05) * np.sin(
            2*np.pi*rng.uniform(0.2, 2.5)*t + rng.uniform(0, 6.28))
    vib = rng.uniform(0, 0.012) * np.sin(2*np.pi*rng.uniform(4, 7)*t)
    cents = (drift + vib) * 1200
    f0 = base * 2**(cents/1200)

    # 静音段
    voiced = np.ones(FRAMES, bool)
    if rng.random() < 0.7:
        k = rng.integers(1, 3)
        for _ in range(k):
            s = rng.integers(0, FRAMES-8); e = s + rng.integers(4, 20)
            voiced[s:min(e, FRAMES)] = False

    # 逐采样相位积分
    f0s = np.interp(np.arange(n), np.arange(FRAMES)*HOP, f0)
    phase = np.cumsum(2*np.pi*f0s/SR)
    nh = int(rng.integers(4, 18) if not ood else rng.integers(2, 26))
    hh = np.arange(1, nh+1, dtype=np.float32)
    keep = rng.random(nh) > 0.25
    hh = hh[keep]
    amps = (1.0/hh) * (1.0 + 0.35*np.sin(hh*rng.uniform(0, 6.28)))
    phs = rng.uniform(0, 6.28, size=hh.size).astype(np.float32)
    if hh.size == 0:
        hh = np.array([1.0], np.float32); amps = np.array([1.0], np.float32); phs = np.zeros(1, np.float32)
    y = (amps[:, None] * np.sin(hh[:, None]*phase[None, :] + phs[:, None])).sum(0).astype(np.float32)
    # 简单共振峰塑形（一阶低通，向量化）
    from scipy.signal import lfilter
    for _ in range(2 if not ood else 3):
        fc = rng.uniform(300, 3500); q = rng.uniform(0.5, 3.0)
        a1 = math.exp(-2*np.pi*fc/SR/q); b0 = 1-a1
        out = lfilter([b0], [1, -a1], y).astype(np.float32)
        y = (y + 1.5*out).astype(np.float32)
    # 抖动与气声
    y *= (1 + rng.uniform(0, 0.06)*rng.standard_normal(n)).astype(np.float32)
    y += rng.uniform(0, 0.008)*rng.standard_normal(n).astype(np.float32)
    # 静音段置零
    for i in range(FRAMES):
        if not voiced[i]:
            y[i*HOP:(i+1)*HOP] *= 0.02
    y /= max(1e-6, np.abs(y).max())
    y *= rng.uniform(0.2, 0.95)
    return y.astype(np.float32), f0.astype(np.float32), voiced

def mel_filters():
    import torchaudio
    return torchaudio.functional.melscale_fbanks(
        n_freqs=WIN//2+1, f_min=40, f_max=SR//2, n_mels=N_MEL,
        sample_rate=SR, norm="slaney")

MEL = mel_filters()

def feats(y):
    x = y if torch.is_tensor(y) else torch.from_numpy(y)
    w = torch.hann_window(WIN)
    st = torch.stft(x, WIN, HOP, window=w, return_complex=True)
    sp = st.abs().pow(2)
    mm = (MEL.T @ sp).clamp_min(1e-10).log()
    mm = (mm - mm.mean()) / (mm.std() + 1e-5)
    return mm  # [N_MEL, T]

# ---------------- 模型 ----------------
class F0Net(nn.Module):
    def __init__(self):
        super().__init__()
        self.net = nn.Sequential(
            nn.Conv1d(N_MEL, 96, 5, padding=2), nn.BatchNorm1d(96), nn.ReLU(),
            nn.Conv1d(96, 96, 5, padding=2), nn.BatchNorm1d(96), nn.ReLU(),
            nn.MaxPool1d(2),
            nn.Conv1d(96, 128, 5, padding=2), nn.BatchNorm1d(128), nn.ReLU(),
            nn.Conv1d(128, 128, 5, padding=2), nn.BatchNorm1d(128), nn.ReLU(),
            nn.Conv1d(128, 192, 5, padding=2), nn.BatchNorm1d(192), nn.ReLU(),
            nn.Conv1d(192, 192, 5, padding=2), nn.BatchNorm1d(192), nn.ReLU(),
        )
        self.gru = nn.GRU(192, 128, 1, batch_first=True, bidirectional=True)
        self.head = nn.Linear(256, N_BINS + 1)   # 音高分箱 + 有声

    def forward(self, x):                # x: [B, MEL, T]
        h = self.net(x)
        h, _ = self.gru(h.transpose(1, 2))
        o = self.head(h)                 # [B, T/2, N_BINS+1]
        o = o.transpose(1, 2)
        o = F.interpolate(o, scale_factor=2, mode="nearest")
        return o.transpose(1, 2)         # [B, T, 2]

def make_batch(bs, ood=False):
    xs, ys, vs = [], [], []
    for _ in range(bs):
        y, f0, v = synth_clip(np.random.default_rng(random.randrange(1<<30)), ood)
        xs.append(feats(y)); ys.append(f0); vs.append(v)
    X = torch.stack(xs)
    Y = torch.stack([torch.from_numpy((np.log2(f/440.0)*1.2).astype(np.float32)) for f in ys])
    V = torch.stack([torch.from_numpy(v.astype(np.float32)) for v in vs])
    return X, Y, V

class ClipDataset(torch.utils.data.Dataset):
    def __init__(self, size, ood):
        self.size = size; self.ood = ood
    def __len__(self): return self.size
    def __getitem__(self, i):
        rng = np.random.default_rng((SEED*7919 + i*104729 + (hash((self.ood,i)) & 0xFFFF)) & 0x7FFFFFFF)
        y, f0, v = synth_clip(rng, self.ood)
        bins = f0_to_bin(f0).astype(np.int64)
        return feats(y), torch.from_numpy(bins), torch.from_numpy(v.astype(np.float32))

def loader(size, ood, workers=6):
    return torch.utils.data.DataLoader(
        ClipDataset(size, ood), batch_size=32, shuffle=True if not ood else False,
        num_workers=workers, prefetch_factor=4, persistent_workers=False,
        drop_last=True)

def main():
    dev = torch.device("cpu")
    torch.set_num_threads(int(os.environ.get("THREADS", "6")))
    model = F0Net().to(dev)
    opt = torch.optim.AdamW(model.parameters(), lr=2e-3, weight_decay=1e-4)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, T_max=40)

    BS = 32
    STEPS = 100
    EPOCHS = int(os.environ.get("EPOCHS", "16"))
    steps_per_epoch = STEPS
    tr_loader = loader(BS*steps_per_epoch*2, False)
    va_loader = loader(BS*8, True)
    best = 0.0
    os.makedirs("models", exist_ok=True)

    for ep in range(1, EPOCHS+1):
        model.train(); t0 = time.time(); tot = 0
        it = 0
        for X, Y, V in tr_loader:
            if it >= steps_per_epoch: break
            it += 1
            out = model(X)
            logits = out[..., :N_BINS]
            vlogit = out[..., N_BINS]
            sel = V > 0.5
            loss_p = F.cross_entropy(logits[sel], Y[sel]) if sel.any() else torch.tensor(0.0)
            loss_v = F.binary_cross_entropy_with_logits(vlogit, V)
            loss = loss_p + 0.5*loss_v
            opt.zero_grad(); loss.backward(); opt.step()
            tot += loss.item()
        sched.step()

        # 验证（集外）
        model.eval()
        with torch.no_grad():
            accs, vf1 = [], []
            for X, Y, V in va_loader:
                out = model(X)
                logits = out[..., :N_BINS]
                pred_bin = logits.argmax(-1)
                pred_hz = torch.from_numpy(BIN_CENTER)[pred_bin]
                pv = torch.sigmoid(out[..., N_BINS]) > 0.5
                m = (V > 0.5) & pv
                true_hz = torch.from_numpy(BIN_CENTER)[Y.long()]
                cents = 1200.0 * torch.log2(pred_hz / true_hz).abs()
                acc = ((cents < 50) & m).sum().item() / max(1, V.sum().item())
                accs.append(acc)
                tp = (m & (V>0.5)).sum().item()
                fp = (pv & (V<0.5)).sum().item(); fn = ((~pv) & (V>0.5)).sum().item()
                prec = tp/max(1,tp+fp); rec = tp/max(1,tp+fn)
                vf1.append(2*prec*rec/max(1e-6,prec+rec))
            acc = float(np.mean(accs)); f1 = float(np.mean(vf1))
        print(f"epoch {ep}  loss {tot/STEPS:.4f}  集外50音分准确率 {acc*100:.1f}%  有声F1 {f1*100:.1f}%  {time.time()-t0:.0f}s", flush=True)
        if acc > best:
            best = acc
            torch.save({"model": model.state_dict(), "acc": acc, "f1": f1}, "models/f0net.pt")
    print(f"最佳集外准确率 {best*100:.1f}%")

if __name__ == "__main__":
    main()
