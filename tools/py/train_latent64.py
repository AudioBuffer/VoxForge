#!/usr/bin/env python3
"""潜空间 64 维残差训练：DTW 对齐 + PCA 潜空间 + 小 MLP

输入 npz（mel_in, residual）→ mel_real = mel_in + residual
  1. DTW 对齐（Sakoe-Chiba 带宽约束）
  2. 用 mel_real 学 64 维潜空间基底（PCA）
  3. 潜空间里算残差目标
  4. 训练 64→64 的 MLP，打印实时 loss

用法: train_latent64.py <in.npz> [epochs]
"""
import sys
import time
import numpy as np


def dtw_path(a, b, band=60):
    """a:[T,D] b:[M,D] → 对齐索引 (i,j) 列表"""
    T, M = len(a), len(b)
    INF = 1e18
    D = np.full((T + 1, M + 1), INF, dtype=np.float64)
    D[0, 0] = 0.0
    # 距离用余弦
    an = a / (np.linalg.norm(a, axis=1, keepdims=True) + 1e-8)
    bn = b / (np.linalg.norm(b, axis=1, keepdims=True) + 1e-8)
    back = np.zeros((T + 1, M + 1), dtype=np.int8)

    for i in range(1, T + 1):
        lo = max(1, i - band)
        hi = min(M, i + band)
        for j in range(lo, hi + 1):
            c = 1.0 - float(an[i - 1] @ bn[j - 1])
            d0, d1, d2 = D[i - 1, j - 1], D[i - 1, j], D[i, j - 1]
            if d0 <= d1 and d0 <= d2:
                D[i, j] = c + d0
                back[i, j] = 0
            elif d1 <= d2:
                D[i, j] = c + d1
                back[i, j] = 1
            else:
                D[i, j] = c + d2
                back[i, j] = 2

    i, j = T, M
    path = []
    while i > 0 and j > 0:
        path.append((i - 1, j - 1))
        b_ = back[i, j]
        if b_ == 0:
            i, j = i - 1, j - 1
        elif b_ == 1:
            i -= 1
        else:
            j -= 1
    return path[::-1]


def main():
    npz = sys.argv[1]
    epochs = int(sys.argv[2]) if len(sys.argv) > 2 else 30
    d = np.load(npz)
    mel_in = d["mel_in"].astype(np.float32)
    resid = d["residual"].astype(np.float32)
    mel_real = mel_in + resid
    print(f"帧 {len(mel_in)}（我们）  {len(mel_real)}（真实）", flush=True)

    # 1) DTW 对齐
    t0 = time.time()
    path = dtw_path(mel_in, mel_real, band=80)
    print(f"DTW 对齐 {len(path)} 对  用时 {time.time()-t0:.1f}s", flush=True)

    ai = np.array([p[0] for p in path])
    bi = np.array([p[1] for p in path])
    X_ours = mel_in[ai]
    X_real = mel_real[bi]
    Y = X_real - X_ours
    print(f"对齐后残差 std {Y.std():.3f}", flush=True)

    # 2) 64 维潜空间（用真实梅尔学主轴）
    mu = X_real.mean(0, keepdims=True)
    C = np.cov((X_real - mu).T)
    w, V = np.linalg.eigh(C)
    K = 64
    Vk = V[:, -K:].astype(np.float32)
    print(f"潜空间 {K} 维，解释方差 {w[-K:].sum()/w.sum()*100:.1f}%", flush=True)

    Zo = ((X_ours - mu) @ Vk).astype(np.float32)
    Zr = ((X_real - mu) @ Vk).astype(np.float32)
    Yz = (Zr - Zo).astype(np.float32)

    # 3) 训练
    rng = np.random.default_rng(0)
    H = 128
    W1 = rng.normal(0, .2, (K, H)).astype(np.float32); b1 = np.zeros(H, np.float32)
    W2 = rng.normal(0, .2, (H, K)).astype(np.float32); b2 = np.zeros(K, np.float32)
    P = [W1, b1, W2, b2]
    M = [np.zeros_like(p) for p in P]
    Vv = [np.zeros_like(p) for p in P]
    lr, B = 2e-3, 256
    n = len(Zo)
    idx = rng.permutation(n)
    split = int(n * .9)
    tr, va = idx[:split], idx[split:]
    t0 = time.time()
    for ep in range(epochs):
        tot = cnt = 0
        for i in range(0, len(tr) - B, B):
            sel = tr[i:i + B]
            x, y = Zo[sel], Yz[sel]
            z1 = x @ W1 + b1; a1 = np.maximum(z1, 0); z2 = a1 @ W2 + b2
            e = z2 - y; tot += (e * e).mean(); cnt += 1
            dz2 = e * 2 / B
            gW2 = a1.T @ dz2; gb2 = dz2.sum(0)
            dz1 = (dz2 @ W2.T) * (z1 > 0)
            gW1 = x.T @ dz1; gb1 = dz1.sum(0)
            for j, (p, g) in enumerate(zip(P, [gW1, gb1, gW2, gb2])):
                M[j] = .9 * M[j] + .1 * g
                Vv[j] = .999 * Vv[j] + .001 * g * g
                p -= lr * (M[j] / (1 - .9 ** (ep + 1))) / (np.sqrt(Vv[j] / (1 - .999 ** (ep + 1))) + 1e-8)
        pv = np.maximum(Zo[va] @ W1 + b1, 0) @ W2 + b2
        vl = ((pv - Yz[va]) ** 2).mean()
        base = (Yz[va] ** 2).mean()
        print(f"epoch {ep+1:2d}/{epochs}  train {tot/max(1,cnt):.4f}  val {vl:.4f}  "
              f"(零基线 {base:.4f})  {time.time()-t0:.1f}s", flush=True)

    np.savez("/tmp/latent64.npz", Vk=Vk, mu=mu, W1=W1, b1=b1, W2=W2, b2=b2)
    print("模型已存 /tmp/latent64.npz", flush=True)


if __name__ == "__main__":
    main()
