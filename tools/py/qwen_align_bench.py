#!/usr/bin/env python3
"""Qwen3-ASR 词级时间戳压测：决定是否走 qwen 对齐路线

只跑 20 秒音频，测：
  - 首次加载耗时
  - 推理耗时
  - 峰值 RSS
  - 时间戳字段结构

用法: qwen_align_bench.py [音频路径] [秒数]
"""
import gc
import resource
import sys
import time

import numpy as np
import soundfile as sf


def rss_mb() -> float:
    return resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024.0


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "/root/workspace/data/opencpop/2001.wav"
    secs = float(sys.argv[2]) if len(sys.argv) > 2 else 20.0

    import torch
    torch.set_num_threads(4)
    from qwen_asr import Qwen3ASRModel

    y, sr = sf.read(path, dtype="float32")
    if y.ndim > 1:
        y = y.mean(1)
    y = y[: int(sr * secs)]
    print(f"音频 {len(y)/sr:.1f}s  sr={sr}  RSS {rss_mb():.0f}MB", flush=True)

    t0 = time.time()
    model = Qwen3ASRModel.from_pretrained(
        "Qwen/Qwen3-ASR-0.6B", dtype=torch.bfloat16, device_map="cpu", max_new_tokens=256)
    load_s = time.time() - t0
    print(f"加载 {load_s:.1f}s  RSS {rss_mb():.0f}MB", flush=True)

    t0 = time.time()
    res = model.transcribe(audio=(y, sr), language="Chinese", return_time_stamps=True)[0]
    infer_s = time.time() - t0
    print(f"推理 {infer_s:.1f}s  RSS {rss_mb():.0f}MB", flush=True)

    text = getattr(res, "text", "")
    print(f"文本: {text[:60]}", flush=True)

    # 找时间戳字段
    ts = None
    for name in ("time_stamps", "timestamps", "words", "word_time_stamps"):
        v = getattr(res, name, None)
        if v is not None:
            ts = v
            print(f"字段名: {name}", flush=True)
            break
    if ts is None:
        print("未找到时间戳字段；对象属性:", [a for a in dir(res) if not a.startswith("_")][:20], flush=True)
        return

    print(f"时间戳条数 {len(ts)}", flush=True)
    for item in list(ts)[:5]:
        print("  ", item, flush=True)

    realtime = len(y) / sr
    print(f"\n结论: 每 {realtime:.0f}s 音频耗时 {infer_s:.0f}s  "
          f"倍率 {infer_s/realtime:.1f}x  峰值 {rss_mb():.0f}MB", flush=True)
    del model
    gc.collect()


if __name__ == "__main__":
    main()
