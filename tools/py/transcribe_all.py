#!/usr/bin/env python3
"""批量转写 OpenCpop 全部歌曲（Whisper-small，中文）"""
import glob, os, sys, time
import numpy as np, soundfile as sf, librosa, torch
from transformers import AutoProcessor, AutoModelForSpeechSeq2Seq

torch.set_num_threads(8)
proc = AutoProcessor.from_pretrained("openai/whisper-small")
model = AutoModelForSpeechSeq2Seq.from_pretrained("openai/whisper-small").eval()

files = sorted(glob.glob("/root/workspace/data/opencpop/*.wav"))
os.makedirs("/root/workspace/data/lyrics", exist_ok=True)
print(f"共 {len(files)} 首", flush=True)

for i, f in enumerate(files):
    name = os.path.splitext(os.path.basename(f))[0]
    out = f"/root/workspace/data/lyrics/{name}.txt"
    if os.path.exists(out):
        print(f"[{i+1}/{len(files)}] {name} 已存在，跳过", flush=True)
        continue
    t0 = time.time()
    y, sr = sf.read(f, dtype="float32")
    if y.ndim > 1:
        y = y.mean(1)
    y = librosa.resample(y, orig_sr=sr, target_sr=16000)
    # 分段（Whisper 上限 30s）
    texts = []
    for s in range(0, len(y), 16000 * 28):
        seg = y[s:s + 16000 * 28]
        if len(seg) < 16000:
            continue
        feats = proc(seg, sampling_rate=16000, return_tensors="pt").input_features
        with torch.no_grad():
            ids = model.generate(feats, language="zh", task="transcribe", max_new_tokens=220)
        texts.append(proc.batch_decode(ids, skip_special_tokens=True)[0].strip())
    text = "".join(texts)
    open(out, "w", encoding="utf-8").write(text)
    print(f"[{i+1}/{len(files)}] {name} {len(y)/16000:.0f}s -> {len(text)} 字  ({time.time()-t0:.0f}s)", flush=True)

print("全部完成", flush=True)
