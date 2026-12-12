"""WSOLA 时域时间伸缩（无相位声码器，无第三方依赖）"""
import numpy as np

def wsola(x, rate, frame=1024, hop=None, tol=256, win=None):
    """把长度变为 len(x)/rate（rate>1 变短），音高不变"""
    x = np.asarray(x, np.float32)
    if hop is None: hop = frame // 2
    if win is None: win = np.hanning(frame).astype(np.float32)
    out_len = int(len(x) / rate) + frame
    out = np.zeros(out_len, np.float32)
    wsum = np.zeros(out_len, np.float32)
    pos = 0.0          # 分析位置（浮点）
    prev_tail = None
    for i in range(0, out_len - frame, hop):
        base = int(round(pos))
        if base + frame >= len(x):
            break
        if prev_tail is None:
            best = base
        else:
            # 在 ±tol 内找与上一帧尾部最相似的起点
            lo = max(0, base - tol)
            hi = min(len(x) - frame, base + tol)
            if hi <= lo:
                best = base
            else:
                cand = x[lo:hi]
                # 互相关（用上一段尾部作为模板）
                tpl = prev_tail
                L = len(tpl)
                scores = np.correlate(cand[:L + (hi - lo) - 1], tpl, mode='valid')
                best = lo + int(np.argmax(scores[:max(1, hi - lo)]))
        seg = x[best:best + frame] * win
        out[i:i + frame] += seg
        wsum[i:i + frame] += win
        prev_tail = x[best + hop: best + hop + (frame - hop)]
        pos += hop * rate
    wsum[wsum < 1e-6] = 1.0
    return out / wsum

def pitch_shift(x, semitones, sr):
    """WSOLA + 重采样实现变调（保留时长）"""
    import librosa
    r = 2.0 ** (semitones / 12.0)
    stretched = wsola(x, 1.0 / r)           # 时长 ×r（wsola 参数是压缩率）
    target_len = len(x)
    idx = np.arange(target_len) * (len(stretched) / target_len)
    out = np.interp(idx, np.arange(len(stretched)), stretched)
    return out.astype(np.float32)
