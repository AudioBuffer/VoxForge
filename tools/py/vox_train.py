#!/usr/bin/env python3
"""VoxForge 残差模型训练框架（自包含，无第三方编辑器依赖）

设计目标：别人拿到这个脚本 + 数据就能复现，不需要理解我们的内部格式。

四个阶段：
  build   音频目录 -> 对齐 -> 渲染 -> 残差 npz
  train   npz -> 潜空间 + MLP -> 模型 npz
  eval    打印指标
  export  导出为引擎可直接加载的二进制

用法示例：
  python3 vox_train.py build  --audio data/opencpop --limit 4
  python3 vox_train.py train  --npz data/residual/*.npz --latent 64 --epochs 40
  python3 vox_train.py eval   --model /tmp/residual_model.npz
  python3 vox_train.py export --model /tmp/residual_model.npz --out /tmp/residual.bin
"""
import argparse
import glob
import json
import os
import subprocess
import sys
import time

import numpy as np


# ---------------------------------------------------------------- 配置
DEFAULTS = {
    "sample_rate": 44100,
    "n_fft": 2048,
    "hop": 512,
    "n_mels": 128,
    "fmin": 40.0,
    "fmax": 16000.0,
    "latent": 64,
    "hidden": 128,
    "epochs": 40,
    "batch": 256,
    "lr": 2e-3,
    "dtw_band": 80,
    "val_ratio": 0.1,
    "kt_dsl": "/tmp/kt_dsl",
}


def log(msg, **kw):
    print(msg, flush=True)


# ---------------------------------------------------------------- 音频/梅尔
def load_audio(path, cfg):
    import soundfile as sf
    import librosa
    y, sr = sf.read(path, dtype="float32")
    if y.ndim > 1:
        y = y.mean(1)
    if sr != cfg["sample_rate"]:
        y = librosa.resample(y, orig_sr=sr, target_sr=cfg["sample_rate"])
    return y


def logmel(y, cfg):
    import librosa
    m = librosa.feature.melspectrogram(
        y=y, sr=cfg["sample_rate"], n_fft=cfg["n_fft"], hop_length=cfg["hop"],
        win_length=cfg["n_fft"], n_mels=cfg["n_mels"], fmin=cfg["fmin"],
        fmax=cfg["fmax"], htk=False, center=True, power=2.0)
    return np.log(np.maximum(m, 1e-5)).T.astype(np.float32)


def extract_f0(y, cfg):
    import librosa
    f0, _, _ = librosa.pyin(y, fmin=80, fmax=800, sr=cfg["sample_rate"],
                            frame_length=cfg["n_fft"], hop_length=cfg["hop"])
    return np.nan_to_num(f0.astype(np.float32))


# ---------------------------------------------------------------- 阶段 1：build
INITIALS = ["zh", "ch", "sh", "b", "p", "m", "f", "d", "t", "n", "l",
            "g", "k", "h", "j", "q", "x", "r", "z", "c", "s"]


def split_syl(py):
    for ini in INITIALS:
        if py.startswith(ini) and len(py) > len(ini):
            return ini, py[len(ini):]
    return "", py


def ssml_from_alignment(items, f0, cfg):
    hop_ms = cfg["hop"] / cfg["sample_rate"] * 1000.0
    lines = ["{", "[synthesizer_start]",
             "[歌词,歌词音素切分,发音时长,发音位置,特殊参数]"]
    for it in items:
        ini, fin = split_syl(it["pinyin"])
        ph = f"{ini}/{fin}" if ini else fin
        dur = max(30, int((it["end"] - it["start"]) * 1000))
        pos = int(it["start"] * 1000)
        lines.append(f"[{it['pinyin']},{ph},{dur},{pos},NaN]")
    lines += ["[synthesizer_end]", "}", "{", "[F0_start]"]
    step = 5
    for i in range(0, len(f0), step):
        if f0[i] <= 0:
            continue
        ms = int(i * hop_ms)
        seg = step * hop_ms
        lines.append(f'["{ms},{ms/1000:.2f}","{int(seg)},{seg/1000:.2f}",'
                     f'"{f0[i]:.1f},{f0[i]/1000:.3f}",NaN]')
    lines += ["[F0_end]", "}"]
    return "\n".join(lines)


def stage_build(args, cfg):
    sys.path.insert(0, os.path.dirname(__file__))
    import align as align_mod

    files = sorted(glob.glob(os.path.join(args.audio, "*.wav")))
    if args.limit:
        files = files[: args.limit]
    os.makedirs(args.out, exist_ok=True)
    log(f"阶段 build: {len(files)} 首")

    for i, wav in enumerate(files):
        name = os.path.splitext(os.path.basename(wav))[0]
        out = os.path.join(args.out, f"{name}.npz")
        if os.path.exists(out):
            log(f"  [{i+1}/{len(files)}] {name} 已存在")
            continue
        t0 = time.time()
        lyric = os.path.join(args.lyrics, f"{name}.txt")
        if not os.path.exists(lyric):
            log(f"  [{i+1}] {name} 缺歌词，跳过")
            continue

        aj = f"/tmp/{name}.align.json"
        # 低内存分块对齐（整首 MMS_FA 会吃掉 3–5GB，导致系统杀进程）
        rc = subprocess.run([sys.executable,
                             os.path.join(os.path.dirname(__file__), "align_chunked.py"),
                             wav, lyric, aj, "20"], check=False).returncode
        if rc != 0:
            log(f"  [{i+1}] {name} 对齐进程失败（{rc}），跳过")
            continue
        items = json.load(open(aj, encoding="utf-8"))
        if not items:
            # 重试一次（内存可能被系统暂时占用）
            time.sleep(20)
            subprocess.run([sys.executable,
                            os.path.join(os.path.dirname(__file__), "align_chunked.py"),
                            wav, lyric, aj, "20"], check=False)
            items = json.load(open(aj, encoding="utf-8"))
        if not items:
            log(f"  [{i+1}] {name} 对齐结果为空（内存不足或音频异常），跳过")
            continue

        y = load_audio(wav, cfg)
        f0 = extract_f0(y, cfg)
        dsl = ssml_from_alignment(items, f0, cfg)
        open("/tmp/_b.dsl", "w", encoding="utf-8").write(dsl)
        # 音色增强：多个共振峰缩放/倾斜组合，模拟极端音色
        variants = []
        rng = np.random.default_rng(abs(hash(name)) % (2**31))
        nvar = args.augment
        for v in range(max(1, nvar)):
            if v == 0:
                fmt, tilt, oq = 1.0, 8.0, 0.40
            else:
                fmt = float(np.clip(rng.normal(1.0, 0.22), 0.65, 1.55))
                tilt = float(np.clip(rng.normal(8.0, 3.0), 2.0, 16.0))
                oq = float(np.clip(rng.normal(0.40, 0.12), 0.22, 0.72))
            outp = f"/tmp/_b{v}.wav"
            subprocess.run([cfg["kt_dsl"], "/tmp/_b.dsl", outp, "female",
                            f"{fmt:.3f}", f"{tilt:.2f}", f"{oq:.3f}"],
                           check=True, capture_output=True)
            variants.append(outp)

        import soundfile as sf
        m_real = logmel(y, cfg)
        for v, op in enumerate(variants):
            ours, _ = sf.read(op, dtype="float32")
            m_ours = logmel(ours, cfg)
            n = min(len(m_real), len(m_ours))
            resid = (m_real[:n] - m_ours[:n]).astype(np.float32)
            suffix = "" if v == 0 else f"_v{v}"
            np.savez_compressed(out.replace(".npz", f"{suffix}.npz"),
                                mel_in=m_ours[:n], residual=resid, f0=f0[:n],
                                meta=np.array([json.dumps(cfg)]))
        log(f"  [{i+1}/{len(files)}] {name} 帧 {n}  "
            f"残差 std {resid.std():.2f}  {time.time()-t0:.0f}s")


# ---------------------------------------------------------------- 阶段 2：train
def dtw_path(a, b, band=80):
    T, M = len(a), len(b)
    INF = 1e18
    D = np.full((T + 1, M + 1), INF)
    D[0, 0] = 0.0
    an = a / (np.linalg.norm(a, axis=1, keepdims=True) + 1e-8)
    bn = b / (np.linalg.norm(b, axis=1, keepdims=True) + 1e-8)
    back = np.zeros((T + 1, M + 1), np.int8)
    for i in range(1, T + 1):
        for j in range(max(1, i - band), min(M, i + band) + 1):
            c = 1.0 - float(an[i - 1] @ bn[j - 1])
            d0, d1, d2 = D[i - 1, j - 1], D[i - 1, j], D[i, j - 1]
            if d0 <= d1 and d0 <= d2:
                D[i, j], back[i, j] = c + d0, 0
            elif d1 <= d2:
                D[i, j], back[i, j] = c + d1, 1
            else:
                D[i, j], back[i, j] = c + d2, 2
    i, j, path = T, M, []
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


def stage_train(args, cfg):
    files = sorted(glob.glob(args.npz)) if os.path.isdir(args.npz) else [args.npz]
    log(f"阶段 train: {len(files)} 个数据文件")
    Xo_all, Xr_all = [], []
    for f in files:
        d = np.load(f)
        mi, rs = d["mel_in"].astype(np.float32), d["residual"].astype(np.float32)
        mr = mi + rs
        path = dtw_path(mi, mr, cfg["dtw_band"])
        ai = np.array([p[0] for p in path])
        bi = np.array([p[1] for p in path])
        Xo_all.append(mi[ai]); Xr_all.append(mr[bi])
        log(f"  {os.path.basename(f)} 对齐 {len(path)} 对")

    Xo = np.concatenate(Xo_all); Xr = np.concatenate(Xr_all)
    Y = Xr - Xo
    log(f"总帧 {len(Xo)}  残差 std {Y.std():.2f}")

    K = cfg["latent"]
    mu = Xr.mean(0, keepdims=True)
    C = np.cov((Xr - mu).T)
    w, V = np.linalg.eigh(C)
    Vk = V[:, -K:].astype(np.float32)
    var = w[-K:].sum() / w.sum() * 100
    log(f"潜空间 {K} 维，解释方差 {var:.1f}%")

    Zo = ((Xo - mu) @ Vk).astype(np.float32)
    Zr = ((Xr - mu) @ Vk).astype(np.float32)
    Yz = (Zr - Zo).astype(np.float32)

    rng = np.random.default_rng(0)
    H = cfg["hidden"]
    W1 = rng.normal(0, .2, (K, H)).astype(np.float32); b1 = np.zeros(H, np.float32)
    W2 = rng.normal(0, .2, (H, K)).astype(np.float32); b2 = np.zeros(K, np.float32)
    P = [W1, b1, W2, b2]
    M = [np.zeros_like(p) for p in P]; Vv = [np.zeros_like(p) for p in P]
    lr, B = cfg["lr"], cfg["batch"]
    n = len(Zo)
    idx = rng.permutation(n)
    split = int(n * (1 - cfg["val_ratio"]))
    tr, va = idx[:split], idx[split:]

    for ep in range(cfg["epochs"]):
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
        log(f"epoch {ep+1:3d}/{cfg['epochs']}  train {tot/max(1,cnt):.4f}  "
            f"val {vl:.4f}  零基线 {base:.4f}")

    np.savez(args.model, Vk=Vk, mu=mu, W1=W1, b1=b1, W2=W2, b2=b2,
             cfg=json.dumps(cfg))
    log(f"模型 -> {args.model}")


# ---------------------------------------------------------------- 阶段 pack
def stage_pack(args, cfg):
    """把 npz 打包成 C++ 训练器能直接读的二进制格式

    格式：
      magic "VXD1" | n(int32) | mel(int32) | 然后 n*mel 个 float32（我们）
      | 然后 n*mel 个 float32（真实）
    """
    files = sorted(glob.glob(args.npz)) if os.path.isdir(args.npz) else [args.npz]
    Xo, Xr = [], []
    for f in files:
        d = np.load(f)
        mi, rs = d["mel_in"].astype(np.float32), d["residual"].astype(np.float32)
        Xo.append(mi); Xr.append(mi + rs)
    Xo = np.concatenate(Xo); Xr = np.concatenate(Xr)
    n, m = Xo.shape
    outp = args.out if args.out.endswith(".bin") else os.path.join(args.out, "dataset.bin")
    os.makedirs(os.path.dirname(outp) or ".", exist_ok=True)
    with open(outp, "wb") as f:
        f.write(b"VXD1")
        f.write(np.array([n, m], dtype="<i4").tobytes())
        f.write(np.ascontiguousarray(Xo, dtype="<f4").tobytes())
        f.write(np.ascontiguousarray(Xr, dtype="<f4").tobytes())
    log(f"打包 {outp}  {n} 帧 x {m} 维  {os.path.getsize(outp)} 字节")
    return outp


# ---------------------------------------------------------------- 阶段 3/4
def stage_eval(args, cfg):
    d = np.load(args.model)
    log(f"模型键: {', '.join(d.files)}")
    log(f"潜空间: {d['Vk'].shape}  MLP: {d['W1'].shape} -> {d['W2'].shape}")


def stage_export(args, cfg):
    d = np.load(args.model)
    with open(args.out, "wb") as f:
        f.write(b"VXRS")                       # magic
        cfgd = json.loads(str(d["cfg"]))
        f.write(json.dumps({"latent": int(d["Vk"].shape[1]),
                            "n_mels": cfgd["n_mels"]}).encode().ljust(128, b"\0"))
        for k in ("mu", "Vk", "W1", "b1", "W2", "b2"):
            arr = np.ascontiguousarray(d[k], dtype="<f4")
            f.write(np.array(arr.shape, dtype="<i4").tobytes())
            f.write(arr.tobytes())
    log(f"{args.out}  {os.path.getsize(args.out)} 字节")


# ---------------------------------------------------------------- 入口
def main():
    p = argparse.ArgumentParser(description="VoxForge residual training framework")
    p.add_argument("stage", choices=["build", "pack", "train", "eval", "export"])
    p.add_argument("--audio", default="data/opencpop")
    p.add_argument("--lyrics", default="/root/workspace/data/lyrics")
    p.add_argument("--out", default="data/residual")
    p.add_argument("--npz", default="data/residual")
    p.add_argument("--model", default="/tmp/residual_model.npz")
    p.add_argument("--limit", type=int, default=0)
    p.add_argument("--augment", type=int, default=1, help="每首歌的音色增强变体数")
    p.add_argument("--latent", type=int, default=DEFAULTS["latent"])
    p.add_argument("--hidden", type=int, default=DEFAULTS["hidden"])
    p.add_argument("--epochs", type=int, default=DEFAULTS["epochs"])
    p.add_argument("--batch", type=int, default=DEFAULTS["batch"])
    p.add_argument("--lr", type=float, default=DEFAULTS["lr"])
    p.add_argument("--dtw-band", type=int, default=DEFAULTS["dtw_band"])
    p.add_argument("--kt-dsl", default=DEFAULTS["kt_dsl"])
    args = p.parse_args()

    cfg = dict(DEFAULTS)
    cfg.update({"latent": args.latent, "hidden": args.hidden,
                "epochs": args.epochs, "batch": args.batch, "lr": args.lr,
                "dtw_band": args.dtw_band, "kt_dsl": args.kt_dsl})

    if args.stage == "build":
        stage_build(args, cfg)
    elif args.stage == "train":
        stage_train(args, cfg)
    elif args.stage == "eval":
        stage_eval(args, cfg)
    elif args.stage == "pack":
        stage_pack(args, cfg)
    else:
        stage_export(args, cfg)


if __name__ == "__main__":
    main()
