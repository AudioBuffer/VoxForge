#!/usr/bin/env python3
"""批量渲染 + ASR 评分：模型只加载一次"""
import subprocess, sys, json
from qwen_asr import Qwen3ASRModel

TEXT = "一闪一闪亮晶晶"
EXPECT = ["一","闪","一","闪","亮","晶","晶"]
SYL = "yi:523 shan:523 yi:523 shan:523 liang:440 jing:440 jing:440"

CONFIGS = [
    ("afgain 0.6", {"afgain":0.6}),
    ("afgain 1.0", {"afgain":1.0}),
    ("afgain 1.6", {"afgain":1.6}),
    ("afgain 2.2", {"afgain":2.2}),
    ("dur 300+af2", {"afgain":2.0, "dur":300}),
    ("dur 200+af2", {"afgain":2.0, "dur":200}),
]

def synth(cfg, out):
    lua = f'''synth.voice("child")
synth.set{{ auto = true, human = 0.0, vstretch = 1.0, cstretch = 1.0, afgain = {cfg.get("afgain",1.0)} }}
synth.phrase{{ text = "{SYL}", dur = {cfg.get("dur",260)} }}
synth.save("{out}")
'''
    open("/tmp/bench.lua","w").write(lua)
    subprocess.run(["/tmp/kt_lua","/tmp/bench.lua"], capture_output=True)

def hit(want, got):
    return sum(1 for c in want if c in got) / max(1,len(want)) * 100

def main():
    print("加载模型…", flush=True)
    model = Qwen3ASRModel.from_pretrained("Qwen/Qwen3-ASR-0.6B",
        dtype="bfloat16", device_map="cpu", max_new_tokens=64)
    print("模型就绪\n", flush=True)
    rows=[]
    for name,cfg in CONFIGS:
        out=f"/tmp/bench_{name.replace(' ','_').replace('+','_')}.wav"
        synth(cfg, out)
        r = model.transcribe(audio=out, language="Chinese")
        got = r[0].text.strip()
        h = hit(TEXT, got)
        rows.append((name,h,got))
        print(f"{name:14s} {h:5.0f}%  {got}", flush=True)
    best=max(rows,key=lambda x:x[1])
    print(f"\n最佳: {best[0]}  {best[1]:.0f}%")

main()
