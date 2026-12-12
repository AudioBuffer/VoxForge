"""WSOLA 时域时间伸缩（归一化互相关对齐，避免叠音）"""
import numpy as np

def wsola(x, rate, frame=1024, hop=None, tol=384):
    """时长变为 len(x)/rate，音高不变"""
    x = np.asarray(x, np.float32)
    if hop is None: hop = frame // 4
    win = np.hanning(frame).astype(np.float32)
    out_len = int(len(x) / rate) + 2 * frame
    out = np.zeros(out_len, np.float32)
    wsum = np.zeros(out_len, np.float32)

    pos = 0.0
    prev_start = None
    for i in range(0, out_len - frame, hop):
        ideal = int(round(pos))
        if ideal + frame >= len(x):
            break
        if prev_start is None:
            best = ideal
        else:
            # 模板：上一次拼接点之后的自然延续
            tpl = x[prev_start + hop: prev_start + hop + (frame - hop)]
            if len(tpl) < hop:
                best = ideal
            else:
                lo = max(0, ideal - tol)
                hi = min(len(x) - len(tpl), ideal + tol)
                if hi <= lo:
                    best = ideal
                else:
                    cand = x[lo:hi + len(tpl)]
                    # 归一化互相关
                    num = np.correlate(cand, tpl, mode='valid')
                    e = np.convolve(cand**2, np.ones(len(tpl)), mode='valid')
                    denom = np.sqrt(np.maximum(e, 1e-9) * np.sum(tpl**2))
                    ncc = num / np.maximum(denom, 1e-9)
                    best = lo + int(np.argmax(ncc[:hi - lo]))
        seg = x[best:best + frame] * win
        out[i:i + frame] += seg
        wsum[i:i + frame] += win
        prev_start = best
        pos += hop * rate
    wsum[wsum < 1e-6] = 1.0
    return out / wsum

def pitch_shift(x, semitones, sr):
    """WSOLA 伸缩 + 重采样，保持时长"""
    r = 2.0 ** (semitones / 12.0)
    stretched = wsola(x, 1.0 / r)
    target = len(x)
    idx = np.arange(target) * (len(stretched) / target)
    return np.interp(idx, np.arange(len(stretched)), stretched).astype(np.float32)
