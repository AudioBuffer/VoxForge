#!/usr/bin/env python3
"""分块强制对齐（低内存版）

把长音频切成 N 秒一块，逐块跑 MMS_FA，块间释放中间张量，
并在每块前检查可用内存，不足则中止。

用法: align_chunked.py <音频> <歌词.txt> <输出.json> [块秒数=20]
"""
import gc
import json
import sys

import numpy as np
import torch
import torchaudio

SR = 16000
BUNDLE = torchaudio.pipelines.MMS_FA
TOKENIZER = BUNDLE.get_tokenizer()

torch.set_num_threads(2)


def avail_mb() -> float:
    try:
        with open("/proc/meminfo") as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    return float(line.split()[1]) / 1024.0
    except OSError:
        pass
    return 99999.0


def load_pinyin_dict(path="/root/workspace/VoxSynth/data/g2p_char.txt"):
    d = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 2:
                continue
            d.setdefault(parts[0], parts[1].split(",")[0].split(":")[0])
    return d


def main():
    audio_path, text_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    chunk_s = float(sys.argv[4]) if len(sys.argv) > 4 else 20.0

    import soundfile as sf
    import librosa

    y, sr = sf.read(audio_path, dtype="float32")
    if y.ndim > 1:
        y = y.mean(1)
    if sr != SR:
        y = librosa.resample(y, orig_sr=sr, target_sr=SR)

    text = open(text_path, encoding="utf-8").read().strip()
    pydict = load_pinyin_dict()
    syls = [pydict[c] for c in text if c in pydict]
    if not syls:
        print("没有可用音节", file=sys.stderr)
        return 1

    total = len(y) / SR
    model = BUNDLE.get_model()
    model.eval()

    # 按音节均分到各块（歌词顺序与时间顺序一致）
    n_chunks = max(1, int(np.ceil(total / chunk_s)))
    per_chunk = int(np.ceil(len(syls) / n_chunks))
    result = []

    for ci in range(n_chunks):
        s, e = int(ci * chunk_s * SR), int(min(len(y), (ci + 1) * chunk_s * SR))
        if e - s < SR // 2:
            break
        if avail_mb() < 800:
            print(f"内存不足，停在块 {ci}", file=sys.stderr)
            break

        seg_syls = syls[ci * per_chunk:(ci + 1) * per_chunk]
        if not seg_syls:
            break

        groups = [[c for c in s2 if c.isalpha()] for s2 in seg_syls]
        flat = [c for g in groups for c in g]
        tids = [int(x[0]) if isinstance(x, (list, tuple)) else int(x)
                for x in TOKENIZER([flat])[0]]

        wav = torch.from_numpy(y[s:e]).unsqueeze(0)
        with torch.inference_mode():
            emission, _ = model(wav)
        log_probs = torch.log_softmax(emission[0], dim=-1)

        # CTC 要求 targets 长度 < 帧数；超出则截断（该块音节过多）
        max_t = max(1, log_probs.shape[0] - 1)
        if len(tids) > max_t:
            print(f"  块 {ci+1}: 字母 {len(tids)} > 帧 {log_probs.shape[0]}，截断到 {max_t}",
                  file=sys.stderr)
            tids = tids[:max_t]
        targets = torch.tensor([tids], dtype=torch.int32)
        try:
            aligned, scores = torchaudio.functional.forced_align(
                log_probs.unsqueeze(0), targets, blank=0)
        except RuntimeError as ex:
            print(f"  块 {ci+1} 对齐失败，跳过: {ex}", file=sys.stderr)
            del wav, emission, log_probs
            gc.collect()
            continue
        spans = torchaudio.functional.merge_tokens(aligned[0], scores[0])

        idx = 0
        for gi, g in enumerate(groups):
            st = en = None
            for _ in g:
                if idx >= len(spans):
                    break
                sp = spans[idx]
                if st is None:
                    st = sp.start
                en = sp.end
                idx += 1
            if st is not None:
                result.append({
                    "index": len(result),
                    "pinyin": seg_syls[gi],
                    "start": round(ci * chunk_s + st * 0.02, 3),
                    "end": round(ci * chunk_s + en * 0.02, 3),
                })

        print(f"块 {ci+1}/{n_chunks}  音节 {len(seg_syls)}  可用 {avail_mb():.0f}MB", flush=True)
        del wav, emission, log_probs, aligned, scores, spans
        gc.collect()

    json.dump(result, open(out_path, "w", encoding="utf-8"),
              ensure_ascii=False, indent=1)
    print(f"{out_path}  {len(result)} 个音节  末尾 {result[-1]['end'] if result else 0:.2f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
