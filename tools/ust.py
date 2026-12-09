#!/usr/bin/env python3
"""UTAU .ust 读写

UTAU 的 ust 是 Shift-JIS 文本，#0000 起每个音符一段，
常用键：Length(音长 tick) Lyric NoteNum Tempo 等。
"""
import sys, re, pathlib

TICKS_PER_BEAT = 480

def read_ust(path):
    raw = pathlib.Path(path).read_bytes()
    for enc in ("cp932", "utf-8", "shift_jis"):
        try:
            text = raw.decode(enc)
            break
        except UnicodeDecodeError:
            continue
    else:
        text = raw.decode("cp932", errors="replace")

    notes, tempo, head = [], 120.0, {}
    cur = None
    for line in text.splitlines():
        line = line.strip()
        if not line:
            continue
        if line.startswith("[#") or line.startswith("#"):
            if cur and "NoteNum" in cur:
                notes.append(cur)
            cur = {}
            continue
        if "=" not in line:
            continue
        k, v = line.split("=", 1)
        k, v = k.strip(), v.strip()
        if cur is None:
            head[k] = v
            if k == "Tempo":
                tempo = float(v)
            continue
        if k == "Tempo":
            tempo = float(v)
        cur[k] = v
    if cur and "NoteNum" in cur:
        notes.append(cur)

    out = []
    pos = 0
    for n in notes:
        length = int(n.get("Length", "480"))
        lyric = n.get("Lyric", "a")
        num = int(n.get("NoteNum", "60"))
        if lyric in ("R", "r", ""):
            pos += length
            continue
        out.append({
            "startMsec": pos / TICKS_PER_BEAT * (60000.0 / tempo),
            "durMsec": length / TICKS_PER_BEAT * (60000.0 / tempo),
            "midi": num,
            "lyric": lyric,
        })
        pos += length
    return {"tempo": tempo, "notes": out, "head": head}


def write_ust(path, project, tempo=120.0):
    lines = ["[#VERSION]", "UST Version120", "",
             "[#SETTING]", f"Tempo={tempo:.2f}", "Tracks=1", "ProjectName=voxforge",
             "VoiceDir=", "OutFile=", "CacheDir=", "Mode2=True", ""]
    pos = 0
    for i, n in enumerate(project["notes"]):
        start_tick = round(n["startMsec"] / (60000.0 / tempo) * TICKS_PER_BEAT)
        length = max(1, round(n["durMsec"] / (60000.0 / tempo) * TICKS_PER_BEAT))
        if start_tick > pos:
            lines += [f"[#{i:04d}]", "Length=" + str(start_tick - pos), "Lyric=R",
                      "NoteNum=60", "PreUtterance=", ""]
            i += 1
        lines += [f"[#{i:04d}]", "Length=" + str(length),
                  "Lyric=" + n["lyric"], "NoteNum=" + str(n["midi"]),
                  "PreUtterance=", ""]
        pos = start_tick + length
    lines += ["[#TRACKEND]", ""]
    pathlib.Path(path).write_text("\n".join(lines), encoding="cp932", errors="replace")


def midi_to_hz(m):
    return 440.0 * 2 ** ((m - 69) / 12)


def main():
    if len(sys.argv) < 3:
        print("用法: ust.py ust2dsl <in.ust> <out.dsl|out.txt>\n"
              "     ust.py dsl2ust <notes.txt> <out.ust> [tempo]")
        return
    cmd = sys.argv[1]
    if cmd == "ust2dsl":
        p = read_ust(sys.argv[2])
        out = sys.argv[3]
        lines = []
        for n in p["notes"]:
            lines.append(f"{n['lyric']}:{midi_to_hz(n['midi']):.0f}")
        if out.endswith(".txt"):
            pathlib.Path(out).write_text(" ".join(lines), encoding="utf-8")
        else:
            dsl = ("{\n[synthesizer_start]\n"
                   "[歌词,歌词音素切分,发音时长,发音位置,特殊参数]\n")
            for n in p["notes"]:
                dsl += f"[{n['lyric']},-,{int(n['durMsec'])},{int(n['startMsec'])},NaN]\n"
            dsl += "[synthesizer_end]\n}\n"
            pathlib.Path(out).write_text(dsl, encoding="utf-8")
        print(f"{len(p['notes'])} 个音符  速度 {p['tempo']:.0f} -> {out}")
    else:
        print("暂不支持写回（先做读入）")

if __name__ == "__main__":
    main()
