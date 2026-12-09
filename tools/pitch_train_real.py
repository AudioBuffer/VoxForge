#!/usr/bin/env python3
"""真实清唱 F0 训练（按歌曲留出做集外）"""
import os, numpy as np, torch, torch.nn as nn, torch.nn.functional as F

D = torch.load("/root/workspace/VoxSynth/data/real_f0/dataset.pt", weights_only=False)
X, Y, V, S = D["X"], D["Y"], D["V"], D["song"]
NB = len(D["bins"]); CENTER = D["bins"]
N_MEL = X.shape[1]

songs = np.unique(S)
rng = np.random.default_rng(0)
rng.shuffle(songs)
test_songs = set(songs[:6].tolist())
tr = np.array([i for i in range(len(S)) if S[i] not in test_songs])
va = np.array([i for i in range(len(S)) if S[i] in test_songs])
print(f"训练段 {len(tr)}  集外段 {len(va)}（{len(test_songs)} 首歌）")

class Net(nn.Module):
    def __init__(self):
        super().__init__()
        self.net = nn.Sequential(
            nn.Conv1d(N_MEL, 128, 5, padding=2), nn.BatchNorm1d(128), nn.ReLU(),
            nn.Conv1d(128, 128, 5, padding=2), nn.BatchNorm1d(128), nn.ReLU(),
            nn.MaxPool1d(2),
            nn.Conv1d(128, 192, 5, padding=2), nn.BatchNorm1d(192), nn.ReLU(),
            nn.Conv1d(192, 192, 5, padding=2), nn.BatchNorm1d(192), nn.ReLU(),
        )
        self.gru = nn.GRU(192, 128, 1, batch_first=True, bidirectional=True)
        self.head = nn.Linear(256, NB + 1)
    def forward(self, x):
        h = self.net(x)
        h, _ = self.gru(h.transpose(1, 2))
        o = self.head(h).transpose(1, 2)
        return F.interpolate(o, scale_factor=2, mode="nearest").transpose(1, 2)

def batch(idx, bs=32):
    k = np.random.choice(idx, bs, replace=len(idx) < bs)
    return X[k], Y[k], V[k]

def main():
    torch.set_num_threads(6)
    net = Net()
    opt = torch.optim.AdamW(net.parameters(), lr=2e-3, weight_decay=1e-4)
    EPOCHS = int(os.environ.get("EPOCHS", "24"))
    STEPS = int(os.environ.get("STEPS", "120"))
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, T_max=EPOCHS)
    best = 0
    for ep in range(1, EPOCHS+1):
        net.train(); tot = 0
        for _ in range(STEPS):
            xb, yb, vb = batch(tr)
            o = net(xb)
            logits, vlog = o[..., :NB], o[..., NB]
            sel = vb > 0.5
            lp = F.cross_entropy(logits[sel], yb[sel]) if sel.any() else torch.tensor(0.)
            lv = F.binary_cross_entropy_with_logits(vlog, vb)
            loss = lp + 0.5*lv
            opt.zero_grad(); loss.backward(); opt.step()
            tot += loss.item()
        sched.step()
        net.eval(); accs = []; f1s = []
        with torch.no_grad():
            for _ in range(20):
                xb, yb, vb = batch(va)
                o = net(xb)
                pb = o[..., :NB].argmax(-1)
                pv = torch.sigmoid(o[..., NB]) > 0.5
                pred = torch.from_numpy(CENTER)[pb]
                true = torch.from_numpy(CENTER)[yb]
                cents = 1200*torch.log2(pred/true).abs()
                m = (vb > 0.5) & pv
                accs.append(((cents < 50) & m).sum().item()/max(1, (vb > 0.5).sum().item()))
                tp = (m & (vb > 0.5)).sum().item(); fp = (pv & (vb < 0.5)).sum().item(); fn = ((~pv) & (vb > 0.5)).sum().item()
                prec = tp/max(1, tp+fp); rec = tp/max(1, tp+fn)
                f1s.append(2*prec*rec/max(1e-6, prec+rec))
        acc, f1 = float(np.mean(accs)), float(np.mean(f1s))
        print(f"epoch {ep:2d}  loss {tot/STEPS:.4f}  集外50音分 {acc*100:.1f}%  有声F1 {f1*100:.1f}%", flush=True)
        if acc > best:
            best = acc
            torch.save({"model": net.state_dict(), "acc": acc, "f1": f1, "bins": CENTER}, "models/f0net_real.pt")
    print(f"最佳 {best*100:.1f}%")

if __name__ == "__main__":
    main()
