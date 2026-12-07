#!/usr/bin/env python3
"""MMS_FA 强制对齐：歌词文本 + 音频 -> 音节级时间戳

流程：
  1. 中文文本 -> 拼音（用项目自带字典）
  2. 拼音 -> 字母序列（MMS_FA 的 uroman 风格）
  3. torchaudio MMS_FA 前向得到帧级发射概率
  4. 强制对齐 -> 每个音节的起止帧

用法: align.py <音频.wav> <歌词.txt> <输出.json>
"""
import json
import sys
import numpy as np
import torch
torch.set_num_threads(2)
import torchaudio
import soundfile as sf
import librosa

SR = 16000
BUNDLE = torchaudio.pipelines.MMS_FA
MODEL = BUNDLE.get_model()
TOKENIZER = BUNDLE.get_tokenizer()


def load_pinyin_dict(path="/root/workspace/VoxSynth/data/g2p_char.txt"):
    d = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 2:
                continue
            ch, readings = parts[0], parts[1].split(",")[0]
            syl = readings.split(":")[0]
            d.setdefault(ch, syl)
    return d


def text_to_syllables(text, pydict):
    out = []
    for ch in text:
        if ch in pydict:
            out.append(pydict[ch])
        elif ch.isascii() and ch.isalpha():
            continue          # 标点/英文跳过
    return out


def syllables_to_letters(syls):
    """拼音 -> 字母序列（每个音节对应一组字母）"""
    groups = []
    for s in syls:
        letters = [c for c in s if c.isalpha()]
        if letters:
            groups.append(letters)
    return groups


def main():
    audio_path, text_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    y, sr = sf.read(audio_path, dtype="float32")
    if y.ndim > 1:
        y = y.mean(1)
    if sr != SR:
        y = librosa.resample(y, orig_sr=sr, target_sr=SR)

    text = open(text_path, encoding="utf-8").read().strip()
    pydict = load_pinyin_dict()
    syls = text_to_syllables(text, pydict)
    groups = syllables_to_letters(syls)
    if not groups:
        print("没有可用音节", file=sys.stderr)
        return 1

    flat = [c for g in groups for c in g]
    token_ids = TOKENIZER([flat])[0]     # 字母 -> token id（返回 [T,1]，取第一列）
    print(f"音节 {len(groups)}  字母 {len(flat)}", flush=True)

    wav = torch.from_numpy(y).unsqueeze(0)
    with torch.inference_mode():
        emission, _ = MODEL(wav)         # [1, T, V]
    log_probs = torch.log_softmax(emission[0], dim=-1)

    ids = [int(x[0]) if isinstance(x, (list, tuple)) else int(x) for x in token_ids]
    targets = torch.tensor([ids], dtype=torch.int32)
    aligned, scores = torchaudio.functional.forced_align(
        log_probs.unsqueeze(0), targets, blank=0)
    spans = torchaudio.functional.merge_tokens(aligned[0], scores[0])

    # 把字母 token 聚合成音节
    result = []
    idx = 0
    for gi, g in enumerate(groups):
        start = None
        end = None
        for _ in g:
            if idx >= len(spans):
                break
            sp = spans[idx]
            if start is None:
                start = sp.start
            end = sp.end
            idx += 1
        if start is not None:
            result.append({
                "index": gi,
                "pinyin": syls[gi],
                "start": round(start * 0.02, 3),
                "end": round(end * 0.02, 3),
            })

    json.dump(result, open(out_path, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print(f"{out_path}  {len(result)} 个音节  末尾 {result[-1]['end']:.2f}s")


if __name__ == "__main__":
    main()
