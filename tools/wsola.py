"""WSOLA 时域时间伸缩（归一化互相关对齐，边界安全）"""
import numpy as np

def wsola(x, rate, frame=1024, hop=None, tol=384):
    """时长变为 len(x)/rate，音高不变"""
    x = np.asarray(x, np.float32)
    if hop is None:
        hop = frame // 4
    win = np.hanning(frame).astype(np.float32)
    out_len = int(len(x) / rate) + 2 * frame
    out = np.zeros(out_len, np.float32)
    wsum = np.zeros(out_len, np.float32)

    pos = 0.0
    prev = None
    for i in range(0, out_len - frame, hop):
        ideal = int(round(pos))
        if ideal + frame >= len(x):
            break
        best = ideal
        if prev is not None:
            t0 = prev + hop
            t1 = t0 + (frame - hop)
            if t1 <= len(x):
                tpl = x[t0:t1]
                lo = max(0, ideal - tol)
                hi = min(len(x) - len(tpl) - 1, ideal + tol)
                if hi > lo and len(tpl) > 0:
                    cand = x[lo:hi + len(tpl)]
                    if len(cand) > len(tpl):
                        num = np.correlate(cand, tpl, mode='valid')
                        e = np.convolve(cand ** 2, np.ones(len(tpl)), mode='valid')
                        den = np.sqrt(np.maximum(e, 1e-9) * float(np.sum(tpl ** 2)))
                        ncc = num / np.maximum(den, 1e-9)
                        k = int(np.argmax(ncc[:max(1, hi - lo)]))
                        best = min(lo + k, len(x) - frame)
        best = max(0, min(best, len(x) - frame))
        out[i:i + frame] += x[best:best + frame] * win
        wsum[i:i + frame] += win
        prev = best
        pos += hop * rate

    wsum[wsum < 1e-6] = 1.0
    return out / wsum

def pitch_shift(x, semitones, sr):
    r = 2.0 ** (semitones / 12.0)
    stretched = wsola(x, 1.0 / r)
    target = len(x)
    idx = np.arange(target) * (len(stretched) / target)
    return np.interp(idx, np.arange(len(stretched)), stretched).astype(np.float32)
