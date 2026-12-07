#!/usr/bin/env python3
"""内网试听服务器 + Git 音频归档

- 点按钮实时合成
- 每次合成写入 audio 分支（worktree），文件名带中文描述
- 页面显示最新音频、最近记录、Git 分支与提交号

用法: audio_server.py [端口]
"""
import io, json, re, os, re, subprocess, sys, time, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import numpy as np
import soundfile as sf

KT_LUA = "/tmp/kt_lua"
KT_SF2 = "/tmp/kt_sf2"
KT_DSL = "/tmp/kt_dsl"
SF2 = "/storage/emulated/0/ 我的文件/TimGM6mb.sf2"
AUDIO_WT = "/tmp/voxaudio"
AUDIO_DIR = os.path.join(AUDIO_WT, "audio")
SR = 44100
LATEST = {"name": "", "desc": ""}
LOCK_BUSY = {"v": False}

SONG_TEXT = ("yi:523 shan:523 yi:784 shan:784 liang:880 jing:880 jing:784 "
             "man:698 tian:698 dou:659 shi:659 xiao:587 xing:587 xing:523")

def git(args):
    return subprocess.run(["git", "-C", AUDIO_WT] + args,
                          capture_output=True, text=True)

def spatialize(mono, pan=0.0, depth=0.0, dist=0.0):
    """ILD + ITD + 前后高频遮掩 + 距离衰减（与 src/pan.h 同模型）"""
    n = len(mono)
    x = mono.astype(np.float32).copy()

    # 距离衰减
    x *= 1.0 / (1.0 + 1.6 * max(0.0, dist))

    # 前后：越靠后高频越少（一阶低通）
    if depth != 0.0:
        back = (depth + 1.0) * 0.5
        cut = 20000.0 * (0.22 ** back)
        a = 1.0 - np.exp(-2.0 * np.pi * cut / SR)
        lp = 0.0; y = np.empty_like(x)
        for i in range(n):
            lp += a * (x[i] - lp)
            y[i] = lp
        x = y

    # 左右：等功率 + ITD（最多 0.63ms）
    a = (pan + 1.0) * 0.5
    gL, gR = float(np.cos(a * np.pi / 2)), float(np.sin(a * np.pi / 2))
    d = int(0.00063 * SR * pan)
    L = np.zeros(n, np.float32); R = np.zeros(n, np.float32)
    if d > 0:
        L[:] = x; R[d:] = x[:n - d]
    elif d < 0:
        R[:] = x; L[-d:] = x[:n + d]
    else:
        L[:] = x; R[:] = x
    L *= gL; R *= gR
    # Haas 展宽：右声道 12ms 早期反射，制造空间感
    d2 = int(0.012 * SR)
    if d2 < n:
        L[d2:] += R[:n - d2] * 0.35
        R[d2:] += L[:n - d2] * 0.22
    return np.stack([L, R], axis=1)

def render(voice, dur_ms):
    lua = "/tmp/voxserve_job.lua"
    wav = "/tmp/voxserve_job.wav"
    open(lua, "w").write(
        f'synth.voice("{voice}")\n'
        f'synth.set{{ auto = true, human = 0.0 }}\n'
        f'synth.phrase{{ text = "{SONG_TEXT}", dur = {dur_ms} }}\n'
        f'synth.save("{wav}")\n')
    subprocess.run([KT_LUA, lua], check=True, capture_output=True)
    y, sr = sf.read(wav, dtype="float32")
    return (y.mean(1) if y.ndim > 1 else y), sr

_PYDICT = None
INITIALS = ["zh","ch","sh","b","p","m","f","d","t","n","l","g","k","h",
            "j","q","x","r","z","c","s"]

def pydict():
    global _PYDICT
    if _PYDICT is None:
        _PYDICT = {}
        try:
            with open("/root/workspace/VoxSynth/data/g2p_char.txt", encoding="utf-8") as f:
                for line in f:
                    parts = line.rstrip("\n").split("\t")
                    if len(parts) < 2: continue
                    _PYDICT.setdefault(parts[0], parts[1].split(",")[0].split(":")[0])
        except OSError:
            pass
    return _PYDICT

def split_syl(py):
    for ini in INITIALS:
        if py.startswith(ini) and len(py) > len(ini):
            return ini, py[len(ini):]
    return "", py

def notes_to_dsl(notes):
    """notes: [{start,dur,midi,char}] -> DSL 文本"""
    d = pydict()
    notes = sorted(notes, key=lambda n: n["start"])
    lines = ["{", "[synthesizer_start]", "[歌词,歌词音素切分,发音时长,发音位置,特殊参数]"]
    for n in notes:
        ch = (n.get("char") or "").strip()
        py = d.get(ch) if ch else None
        if not py:
            py = "a"
        ini, fin = split_syl(py)
        ph = f"{ini}/{fin}" if ini else fin
        dur = max(60, int(n["dur"]))
        pos = max(0, int(n["start"]))
        lines.append(f"[{py},{ph},{dur},{pos},NaN]")
    lines += ["[synthesizer_end]", "}", "{", "[F0_start]"]
    for n in notes:
        hz = 440.0 * (2 ** ((int(n["midi"]) - 69) / 12))
        pos = max(0, int(n["start"]))
        dur = max(60, int(n["dur"]))
        lines.append(f'["{pos},{pos/1000:.2f}","{dur},{dur/1000:.2f}","{hz:.1f},{hz/1000:.3f}",NaN]')
    lines += ["[F0_end]", "}"]
    return "\n".join(lines)

MELODY = ["C5","C5","G5","G5","A5","A5","G5","F5","F5","E5","E5","D5","D5","C5"]

FLUTE = ["C5","C5","G5","G5","A5","A5","G5","F5","F5","E5","E5","D5","D5","C5"]

def flute_orbit(turns=3.0, turn_sec=2.2, step=0.26):
    """长笛环绕：声像绕头转（无干声人声）"""
    total = int((len(FLUTE) * step + 1.5) * SR)
    mono = np.zeros(total, np.float32)
    for i in range(int(np.ceil(turns * turn_sec / (len(FLUTE) * step)))):
        for j, n in enumerate(FLUTE):
            p = "/tmp/voxserve_flute.wav"
            subprocess.run([KT_SF2, p, SF2, "73", f"{step:.3f}", n], capture_output=True)
            y, _ = sf.read(p, dtype="float32")
            y = y.mean(1) if y.ndim > 1 else y
            off = int((i * len(FLUTE) + j) * step * SR)
            if off >= total: break
            e = min(total, off + len(y))
            mono[off:e] += y[:e - off]
    n = len(mono)
    t = np.arange(n) / SR
    w = 2 * np.pi / turn_sec
    pan = np.sin(w * t); depth = np.cos(w * t)
    a = (pan + 1) * 0.5
    gL = np.cos(a * np.pi / 2); gR = np.sin(a * np.pi / 2)
    out = np.zeros((n, 2), np.float32)
    seg = 512; lp = 0.0
    for s0 in range(0, n, seg):
        e = min(n, s0 + seg)
        back = (depth[s0] + 1) * 0.5
        cut = 20000.0 * (0.22 ** back)
        alpha = 1 - np.exp(-2 * np.pi * cut / SR)
        for i in range(s0, e):
            lp += alpha * (mono[i] - lp)
            out[i, 0] = lp * gL[i]
            out[i, 1] = lp * gR[i]
    return out

def piano_panned(step_sec, gain=0.5):
    """每个音符单独渲染，左右交替声像"""
    total = int((len(MELODY) * step_sec + 1.2) * SR)
    buf = np.zeros((total, 2), np.float32)
    for i, note in enumerate(MELODY):
        p = "/tmp/voxserve_note.wav"
        subprocess.run([KT_SF2, p, SF2, "0", f"{step_sec:.3f}", note],
                       capture_output=True)
        y, _ = sf.read(p, dtype="float32")
        y = y.mean(1) if y.ndim > 1 else y
        pan = -0.65 if i % 2 == 0 else 0.65
        st = spatialize(y, pan=pan, depth=-0.1, dist=0.15)
        off = int(i * step_sec * SR)
        e = min(total, off + len(st))
        buf[off:e] += st[:e - off] * gain
    return buf

def bass(track_sec):
    p = "/tmp/voxserve_bass.wav"
    subprocess.run([KT_SF2, p, SF2, "32", f"{track_sec:.2f}", "C3"],
                   capture_output=True)
    y, _ = sf.read(p, dtype="float32")
    return (y.mean(1) if y.ndim > 1 else y)

def archive(data, desc):
    os.makedirs(AUDIO_DIR, exist_ok=True)
    name = f"{time.strftime('%Y%m%d-%H%M%S')}_{desc}.wav"
    with open(os.path.join(AUDIO_DIR, name), "wb") as f:
        f.write(data)
    r = git(["add", f"audio/{name}"])
    if r.returncode:
        print("git add 失败:", r.stderr, flush=True)
    git(["-c", "user.email=dev@local", "-c", "user.name=vox",
         "commit", "-q", "-m", f"试听：{desc}"])
    LATEST["name"] = name
    LATEST["desc"] = desc
    return name

def repo_view():
    """所有分支 + 最近提交 + 文件数/体积"""
    brs = git(["branch", "--format=%(refname:short)"]).stdout.split()
    out = []
    for b in brs:
        ref = f"refs/heads/{b}"
        log = git(["log", "--pretty=%h|%ad|%s", "--date=format:%m-%d %H:%M",
                   "-n", "8", ref, "--"]).stdout.strip().splitlines()
        commits = []
        for ln in log:
            if not ln: continue
            h, d, m = ln.split("|", 2)
            commits.append({"hash": h, "date": d, "msg": m})
        cnt = git(["rev-list", "--count", f"refs/heads/{b}"]).stdout.strip() or "0"
        tree = git(["ls-tree", "-r", "-l", "-z", f"refs/heads/{b}"]).stdout
        files = [x for x in tree.split("\x00") if x.strip()]
        size = 0
        for ln in files:
            parts = ln.split("\t", 1)[0].split()
            if len(parts) >= 4:
                try: size += int(parts[3])
                except ValueError: pass
        out.append({"name": b, "count": cnt, "files": len(files),
                    "size": size, "commits": commits})
    cats = {"code": ["clean", "master"], "audio": ["audio"],
            "models": ["models"], "data": ["data"]}
    return {"branches": out, "categories": cats}

def commit_files(branch, h):
    r = git(["-c", "core.quotePath=false", "show", "--name-only",
             "--pretty=format:", h])
    files = [x.strip() for x in r.stdout.splitlines() if x.strip()]
    return {"hash": h, "files": files}

def git_state():
    br = git(["rev-parse", "--abbrev-ref", "HEAD"]).stdout.strip()
    n = git(["rev-list", "--count", "HEAD"]).stdout.strip()
    log = git(["log", "--pretty=%h|%ad|%s", "--date=format:%m-%d %H:%M",
               "-n", "40"]).stdout.strip().splitlines()
    rows = []
    for ln in log:
        if not ln: continue
        h, d, m = ln.split("|", 2)
        files = git(["-c", "core.quotePath=false", "show", "--name-only", "--pretty=format:", h]).stdout
        wav = ""
        for f in files.splitlines():
            f = f.strip()
            if f.endswith(".wav"):
                wav = os.path.basename(f)
        rows.append({"hash": h, "date": d, "msg": m, "file": wav})
    return {"branch": br, "count": n, "log": rows}

PAGE = """<!doctype html><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<title>VoxForge 归档</title>
<style>
*{box-sizing:border-box}
body{background:#0f1216;color:#c8d0de;font-family:system-ui;margin:0;padding:14px}
h1{font-size:16px;margin:0 0 2px}
.sub{font-size:11px;color:#6f7a8c;margin-bottom:14px}
.cat{font-size:11px;letter-spacing:1px;color:#5f6a7c;margin:16px 0 6px}
.br{background:#151a21;border:1px solid #242c37;padding:11px;margin-bottom:8px;
cursor:pointer}
.br:active{border-color:#4E9CF5}
.bname{font-size:14px;font-weight:600}
.meta{font-size:11px;color:#6f7a8c;margin-top:3px}
.dot{width:8px;height:8px;border-radius:50%;display:inline-block;margin-right:6px}
.commits{display:none;border-top:1px solid #1e242c;margin-top:9px;padding-top:7px}
.cm{padding:6px 2px;font-size:12px}
.chash{color:#4E9CF5;font-family:ui-monospace,monospace;margin-right:6px}
.files{display:none;padding:6px 0 2px 14px}
.file{font-size:12px;padding:4px 0;color:#9aa6b8;cursor:pointer}
.file:active{color:#4E9CF5}
audio{width:100%;margin-top:10px}
button{background:#1d222b;color:#c8d0de;border:1px solid #2c3340;border-radius:0;
padding:11px;width:100%;font-size:13px;margin-bottom:10px}
</style>
<h1>VoxForge 归档</h1>
<div class=sub id=sub>加载中…</div>
<button onclick="synth()">合成新音频</button>
<audio id=au controls></audio>
<div id=repo></div>
<script>
const CATNAME={code:'代码',audio:'中间存档',models:'模型',data:'数据'};
function fmt(b){ return b>1048576?(b/1048576).toFixed(1)+'MB':(b/1024).toFixed(0)+'KB'; }
function load(){
  fetch('/repo').then(r=>r.json()).then(d=>{
    const byName={}; d.branches.forEach(b=>byName[b.name]=b);
    let html='';
    for(const [cat,names] of Object.entries(d.categories)){
      html+='<div class=cat>'+CATNAME[cat]+'</div>';
      for(const n of names){
        const b=byName[n]; if(!b) continue;
        html+='<div class=br><div class=bname>'+b.name+'</div>'+
          '<div class=meta>'+b.count+' 次提交 · '+b.files+' 个文件 · '+fmt(b.size)+'</div>'+
          '<div class=commits>';
        b.commits.forEach(c=>{
          html+='<div class=cm><span class=chash>'+c.hash+'</span>'+c.msg+
                ' <span style="color:#5f6a7c">'+c.date+'</span></div>';
        });
        html+='</div></div>';
      }
    }
    document.getElementById('repo').innerHTML=html;
    document.querySelectorAll('.br').forEach(el=>{
      el.addEventListener('click',ev=>{
        const c=el.querySelector('.commits');
        c.style.display = c.style.display==='block'?'none':'block';
      });
    });
    document.getElementById('sub').textContent=
      d.branches.length+' 个分支 · '+d.branches.reduce((a,b)=>a+ +b.count,0)+' 次提交';
  });
}
function synth(){
  document.getElementById('sub').textContent='合成中…';
  fetch('/synth?voice=child&dur=260&inst=2').then(r=>r.text()).then(n=>{
    document.getElementById('sub').textContent='已生成 '+n;
    const au=document.getElementById('au');
    au.src='/audio/'+encodeURIComponent(n); au.play(); load();
  });
}
load();
</script>"""



class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass

    def _send(self, code, body, ctype="text/html; charset=utf-8"):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        if self.path == "/render_notes":
            n = int(self.headers.get("Content-Length", "0"))
            try:
                body = json.loads(self.rfile.read(n) or b"{}")
            except Exception:
                return self._send(400, b"bad json")
            notes = body.get("notes", [])
            voice = body.get("voice", "male")
            if not notes:
                return self._send(200, json.dumps({"error": "没有音符"}).encode(),
                                  "application/json")
            dsl = notes_to_dsl(notes)
            dslp, wavp = "/tmp/voxserve_notes.dsl", "/tmp/voxserve_notes.wav"
            open(dslp, "w", encoding="utf-8").write(dsl)
            r = subprocess.run([KT_DSL, dslp, wavp, voice],
                               capture_output=True, text=True)
            if r.returncode != 0 or not os.path.exists(wavp):
                return self._send(200, json.dumps(
                    {"error": (r.stderr or "渲染失败").strip()[:300],
                     "dsl": dsl}).encode(), "application/json")
            y, sr = sf.read(wavp, dtype="float32")
            mono = y.mean(1) if y.ndim > 1 else y
            st = spatialize(mono, 0.0, -0.2, 0.2)
            st *= 0.9 / max(1e-6, float(np.abs(st).max()))
            bio = io.BytesIO()
            sf.write(bio, st, sr, format="WAV")
            chars = "".join((x.get("char") or "") for x in notes)[:8] or "旋律"
            name = archive(bio.getvalue(), f"卷帘_{chars}_{voice}")
            return self._send(200, json.dumps({"name": name}).encode(),
                              "application/json")
        if self.path != "/render":
            return self._send(404, b"?")
        n = int(self.headers.get("Content-Length", "0"))
        try:
            body = json.loads(self.rfile.read(n) or b"{}")
        except Exception:
            return self._send(400, b"bad json")
        dsl = body.get("dsl", "")
        voice = body.get("voice", "male")
        if not dsl.strip():
            return self._send(200, json.dumps({"error": "DSL 为空"}).encode(),
                              "application/json")
        dslp = "/tmp/voxserve_edit.dsl"
        wavp = "/tmp/voxserve_edit.wav"
        open(dslp, "w", encoding="utf-8").write(dsl)
        r = subprocess.run([KT_DSL, dslp, wavp, voice], capture_output=True, text=True)
        if r.returncode != 0 or not os.path.exists(wavp):
            return self._send(200, json.dumps(
                {"error": (r.stderr or "渲染失败").strip()[:300]}).encode(),
                "application/json")
        y, sr = sf.read(wavp, dtype="float32")
        mono = y.mean(1) if y.ndim > 1 else y
        st = spatialize(mono, 0.0, -0.2, 0.2)
        st *= 0.9 / max(1e-6, float(np.abs(st).max()))
        bio = io.BytesIO()
        sf.write(bio, st, sr, format="WAV")
        name = archive(bio.getvalue(), f"编辑器_{voice}")
        return self._send(200, json.dumps({"name": name}).encode(),
                          "application/json")

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        if u.path == "/":
            return self._send(200, PAGE.encode())
        if u.path == "/repo":
            return self._send(200, json.dumps(repo_view()).encode(), "application/json")
        if u.path.startswith("/commit/"):
            h = u.path[len("/commit/"):]
            if not re.fullmatch(r"[0-9a-f]{4,40}", h):
                return self._send(400, b"bad")
            return self._send(200, json.dumps(commit_files("", h)).encode(),
                              "application/json")
        if u.path.startswith("/raw/"):
            rest = urllib.parse.unquote(u.path[len("/raw/"):])
            if "/" not in rest:
                return self._send(400, b"bad")
            br, path = rest.split("/", 1)
            r = subprocess.run(["git", "-C", os.path.dirname(AUDIO_WT) + "/VoxSynth",
                                "show", f"{br}:{path}"], capture_output=True)
            if r.returncode != 0:
                return self._send(404, b"missing")
            ctype = "audio/wav" if path.endswith(".wav") else "text/plain; charset=utf-8"
            return self._send(200, r.stdout, ctype)
        if u.path == "/state":
            st = git_state()
            st["latest"] = LATEST["name"]
            return self._send(200, json.dumps(st).encode(), "application/json")
        if u.path == "/audio/":
            return self._send(404, b"no")
        if u.path.startswith("/audio/"):
            name = urllib.parse.unquote(u.path[len("/audio/"):])
            if "/" in name or not name.endswith(".wav"):
                return self._send(400, b"bad")
            p = os.path.join(AUDIO_DIR, name)
            if not os.path.exists(p):
                return self._send(404, b"missing")
            return self._send(200, open(p, "rb").read(), "audio/wav")
        if u.path == "/synth":
            if LOCK_BUSY["v"]:
                return self._send(429, b"busy")
            LOCK_BUSY["v"] = True
            try:
                voice = q.get("voice", ["male"])[0]
                dur = int(q.get("dur", ["260"])[0])
                inst = int(q.get("inst", ["0"])[0])
                y, sr = render(voice, dur)
                # 主唱居中 + 左右各一层延迟副本（去相关的双轨，制造宽度）
                main = spatialize(y, pan=0.0, depth=-0.25, dist=0.2)
                dL, dR = int(0.021 * SR), int(0.033 * SR)
                dbl = np.zeros_like(main)
                if dL < len(y): dbl[dL:, 0] += y[:len(y) - dL] * 0.45
                if dR < len(y): dbl[dR:, 1] += y[:len(y) - dR] * 0.40
                st = main + dbl
                desc = f"{'男声' if voice=='male' else '童声'}_{dur}ms"
                if inst == 3:
                    st = flute_orbit(3.0, 2.2, dur / 1000.0)
                    desc = "长笛环绕3圈"
                elif inst == 2:
                    step = dur / 1000.0
                    pn = piano_panned(step, 0.55)
                    n = max(len(st), len(pn))
                    buf = np.zeros((n, 2), np.float32)
                    buf[:len(st)] += st
                    buf[:len(pn)] += pn
                    st = buf
                    desc += "_钢琴左右跳"
                elif inst:
                    b = bass(min(4.0, dur * 14 / 1000.0))
                    n = max(len(st), len(b))
                    buf = np.zeros((n, 2), np.float32)
                    buf[:len(st)] += st
                    bL = spatialize(b, pan=-0.45, depth=0.35, dist=0.45)
                    bR = spatialize(b, pan=0.45, depth=0.35, dist=0.45)
                    n2 = min(len(bL), len(bR))
                    bb = np.stack([bL[:n2, 0] * 0.32, bR[:n2, 1] * 0.32], 1)
                    buf[:n2] += bb
                    st = buf
                    desc += "_低音"
                st *= 0.9 / max(1e-6, float(np.abs(st).max()))
                bio = io.BytesIO()
                sf.write(bio, st, sr, format="WAV")
                name = archive(bio.getvalue(), desc)
                return self._send(200, name.encode(), "text/plain")
            except Exception as e:
                return self._send(500, str(e).encode())
            finally:
                LOCK_BUSY["v"] = False
        self._send(404, b"?")

if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8090
    print(f"http://192.168.1.6:{port}/", flush=True)
    ThreadingHTTPServer(("0.0.0.0", port), H).serve_forever()
