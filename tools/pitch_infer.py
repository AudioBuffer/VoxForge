#!/usr/bin/env python3
"""用训练好的 F0Net 提取音高曲线
用法: python3 tools/pitch_infer.py <wav> [out.txt]
"""
import sys, numpy as np, torch, soundfile as sf

sys.path.insert(0, __file__.rsplit('/',1)[0])
from pitch_train import F0Net, feats, BIN_CENTER, N_BINS, HOP, SR

def load():
    ck = torch.load("models/f0net.pt", map_location="cpu", weights_only=False)
    net = F0Net(); net.load_state_dict(ck["model"]); net.eval()
    return net, ck.get("acc", 0)

def extract(path):
    net, acc = load()
    y, sr = sf.read(path, dtype="float32")
    if y.ndim > 1: y = y.mean(1)
    if sr != SR:
        import librosa; y = librosa.resample(y, orig_sr=sr, target_sr=SR)
    outs = []
    with torch.no_grad():
        for i in range(0, max(1, len(y) - SR//4), SR//2):
            seg = y[i:i+SR]
            if len(seg) < SR: seg = np.pad(seg, (0, SR-len(seg)))
            o = net(feats(seg).unsqueeze(0))
            b = o[..., :N_BINS].argmax(-1)[0].numpy()
            v = torch.sigmoid(o[..., N_BINS])[0].numpy() > 0.5
            hz = BIN_CENTER[b]
            for k, (h, vv) in enumerate(zip(hz, v)):
                t = (i + k*HOP) / SR
                outs.append((t, float(h) if vv else 0.0))
    return outs, acc

def main():
    if len(sys.argv) < 2:
        print("用法: pitch_infer.py <wav> [out.txt]"); return
    outs, acc = extract(sys.argv[1])
    dst = sys.argv[2] if len(sys.argv) > 2 else None
    lines = [f"{t:.3f} {f:.1f}" for t, f in outs]
    if dst:
        open(dst, "w").write("\n".join(lines))
        print(f"{len(lines)} 帧 -> {dst}（模型集外准确率 {acc*100:.1f}%）")
    else:
        print("\n".join(lines[:10]))
        print(f"…共 {len(lines)} 帧")

if __name__ == "__main__":
    main()
