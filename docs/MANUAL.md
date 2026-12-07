# VoxForgeSynth-101 源码手册（自动生成）

生成时间：由 tools/py/gen_manual.sh 产出，覆盖 src/、tools/、third_party/klatt-tts/。

## 调用链总览

```
kt_lua (Lua 脚本)
  └─ KtLua::call   ── Lua 全局函数 synth.voice/set/phrase/tone/save
       └─ parseText (src/ir.h)         DSL 文本 → Project
            └─ BuildSegments (synth_internal.cc)  音素 → SynthFrame 序列
                 └─ KlattSynth::Render (klatt.cc) 逐帧 → 波形
                      └─ RenderFrame：LF 声门源 → F1..F10 级联 → 唇辐射
kt_dsl (命令行)  ── 同上，输入 DSL 文件
kt_sing (命令行) ── midi.h 读谱 → pitch_curve.h 生成 F0 → 同上
kt_ai   (命令行) ── wav → Mel128 → 残差 MLP(VXRS) → NSF(ORT) → wav
kt_diff (命令行) ── wav → Mel128 → DDIM 潜空间扩散(VXDM) → NSF → wav
```

## 核心头文件 src/*.h

### src/air.h
- `AirLayer(double fs) : fs_(fs), rng_(20260401u)`
- `apply(std::vector<float>& pcm, double amount = 0.03, double centerHz = 8000.0, double q = 0.7)`
- `env(pcm.size(), 0.0f)`
- `uni(-1.0, 1.0)`

### src/breath.h
- `BreathSynth(double fs) : fs_(fs), rng_(12345u)`
- `out(n, 0.0f)`
- `render(BreathKind kind, double durSec)`
- `uni(-1.0, 1.0)`

### src/crossfade.h
- `crossfadeJoin(const std::vector<float>& a, const std::vector<float>& b, int crossMs, double fs)`
- `out(cut + std::max(b.size(), x), 0.0f)`

### src/dsl_lint.h
- `countSpecial(const std::string& raw)`
- `kKey(R"((TS|FP|FI|GI|VI|BZCG))")`
- `kNum(R"([-+]?\d*\.?\d+)")`
- `lintDsl(const std::string& src)`
- `pairNumbers(const std::string& field)`
- `splitTopLevel(const std::string& s)`

### src/dsl_regex.h
- `kKey(R"((TS|FP|FI|GI|VI|BZCG))")`
- `kNum(R"([-+]?\d*\.?\d+)")`
- `kPair(R"(F([1-6])\s*,\s*([-+]?\d+))")`
- `kPoint(R"('(\d+)\s*,\s*([-+]?\d*\.?\d+)')")`
- `kQuoted(R"('([-+]?\d*\.?\d*)')")`
- `kVal(R"(TS\s*,?\s*([-+]?\d*\.?\d+))")`
- `num(const std::string& s)`
- `parseSpecialRegex(const std::string& raw)`

### src/dsp.h
- `Synth(double fs = 48000.0) : fs_(fs)`
- `config()`
- `mag(N)`
- `noise(int kind, double t, double dur)`
- `out(N, 0.0f)`
- `render(const std::vector<Note>& score, double total)`
- `setConfig(const Config& c)`
- `source(double f0)`
- `track(double x)`
- `updateCoeffs(const std::array<double, 6>& f, const std::array<double, 6>& b)`

### src/easing.h
- `Slew(double tauMs = 20.0) : tau_(tauMs)`
- `byName(const std::string& n)`
- `ease()`
- `easeIn()`
- `easeOut()`
- `eval(double t)`
- `linear()`
- `sampleX(double u)`
- `sampleY(double u)`
- `sampleY(u)`
- `setTau(double tauMs)`
- `sharp()`
- `soft()`
- `solveU(double x)`
- `step(double current, double target, double dtMs)`

### src/g2p_hybrid.h
- `analyze(const std::string& text)`
- `isPolyphone(const std::string& ch)`
- `loadDict(const std::string& path)`
- `loadPolyphones(const std::string& path)`
- `s(line)`

### src/g2p_model.h
- `a1((size_t)h1_), a2((size_t)h2_)`
- `charId(const std::string& s)`
- `load(const std::string& path)`
- `m((size_t)r * c)`
- `ok()`
- `predict(const std::vector<std::string>& ctx, int pos, std::string& syl, int& tone)`
- `x((size_t)in, 0.0f)`

### src/g2p_phrase.h
- `analyze(const std::string& text)`
- `charCount()`
- `isPolyphone(const std::string& ch)`
- `loadChars(const std::string& path)`
- `loadPhrases(const std::string& path)`
- `parseList(const std::string& s, std::vector<Read>& out)`
- `phraseCount()`
- `s(line, (size_t)n)`

### src/g2p_svs.h
- `g2pSvs(const std::string& text)`
- `s(ini)`
- `splitInitial(const std::string& py, std::string& final)`
- `svsSplit(const std::string& py)`

### src/g2p_tts.h
- `g2pSvs(text)`
- `hasModel()`
- `load(const std::string& onnxPath)`
- `toPhonemes(const std::string& text)`

### src/inn.h
- `backwardT(const float* dy, float* dx)`
- `dim()`
- `forward(const float* x, float* y)`
- `forward(const std::vector<float>& x, std::vector<float>& y)`
- `h((size_t)hidden_, 0.0f), out((size_t)half_ * 2, 0.0f)`
- `init(int dim, float scale = 0.05f, unsigned seed = 1u)`
- `init(int r, int c, float scale, unsigned seed)`
- `inverse(const std::vector<float>& y, std::vector<float>& x)`
- `params()`

### src/inn_stack.h
- `dim()`
- `forward(const std::vector<float>& x, std::vector<float>& y)`
- `init(int dim, int layers, float scale = 0.05f, unsigned seed = 1u)`
- `inverse(const std::vector<float>& y, std::vector<float>& x)`
- `layers()`
- `out(v.size())`
- `params()`
- `permute(std::vector<float>& v)`
- `permuteInv(std::vector<float>& v)`
- `storedActivations()`

### src/ir.h
- `in(src)`
- `loadBinary(const std::vector<uint8_t>& buf, std::string& error)`
- `parseSpecial(const std::string& raw)`
- `parseText(const std::string& s, std::string& error)`
- `readIntAt(const std::string& s, size_t pos, int def = 0)`
- `saveBinary()`
- `splitTop(const std::string& s)`
- `toNum(const std::string& s, double def = 0.0)`
- `totalMs()`
- `trim(const std::string& s)`

### src/japanese.h
- `kanaTable()`
- `kanaToIpa(const std::string& text)`

### src/latent.h
- `decode(const std::vector<std::vector<float>>& z, int targetFrames, int bins)`
- `diffuse(std::vector<std::vector<float>>& z, int steps = 0)`
- `encode(const std::vector<std::vector<float>>& mel)`
- `mel((size_t)targetFrames, std::vector<float>((size_t)bins, 0.0f))`
- `setShape(const LatentShape& s)`
- `shape()`
- `z((size_t)zT, std::vector<float>((size_t)shape_.channels, 0.0f))`

### src/mel128.h
- `buf((size_t)kNfft)`
- `buildBank()`
- `c((size_t)kMels + 2)`
- `compute(const std::vector<float>& x)`
- `fft(std::vector<std::complex<float>>& a)`
- `out(frames, std::vector<float>((size_t)kMels, 0.0f))`
- `p((size_t)x.size() + 2 * (size_t)pad)`
- `power((size_t)half + 1)`
- `w((float)std::cos(ang), (float)std::sin(ang))`
- `win(kNfft)`
- `wk(1)`

### src/midi.h
- `loadMidi(const std::string& path, MidiSong& song, std::string& err)`
- `open(16)`
- `readBE(const uint8_t* p, int n)`
- `readVarLen(const std::vector<uint8_t>& d, size_t& pos)`
- `writeMidi(const std::string& path, const std::vector<MidiNote>& notes, int bpm = 120)`

### src/ort_session.h
- `error()`
- `loadApi()`
- `open(const std::string& modelPath, int threads = 4)`
- `run2(const std::vector<float>& melA, const std::vector<int64_t>& melShape, const std::vector<float>& f0A,)`

### src/phoneme_names.h
- `ipaToAscii(const std::string& ipa)`

### src/pinyin_dict.h
- `load(const std::string& path)`
- `lookup(const std::string& ch, DictEntry& out)`
- `size()`

### src/pinyin_ipa.h
- `finalIpa()`
- `initialIpa()`
- `pinyinToIpa(const std::string& py)`
- `s(c)`

### src/pitch_curve.h
- `autoPitchCurve(const std::vector<PitchNote>& notes, double totalSec, double frameMs = 5.0)`
- `f0(n, 0.0f)`
- `renderPitchCurve(const std::vector<PitchNote>& notes, double totalSec, double frameMs = 5.0, double vibratoPhase0 = 0)`
- `renderPitchCurve(tuned, totalSec, frameMs)`
- `smoothstep(double u)`

### src/prosody.h
- `pinyinToIpaToned(const std::string& py, int tone)`
- `s(v)`
- `stretchVowel(const std::string& ipa, int n)`
- `stretchVowel(pinyinToIpa(py), toneStretch(tone))`
- `toneStretch(int tone)`

### src/residual.h
- `ResidualModel(double fs) : fs_(fs), rng_(98765u)`
- `render(const ResidualFrame& fr, size_t samples, std::vector<float>& out)`
- `uni(-1.0f, 1.0f)`

### src/ring.h
- `RingReader(RingHeader* h, const float* data) : h_(h), data_(data)`
- `RingWriter(RingHeader* h, float* data) : h_(h), data_(data)`
- `close()`
- `closed()`
- `read(float* dst, size_t n)`
- `write(const float* src, size_t n)`

### src/timestretch.h
- `norm(outLen + frame, 0.0f)`
- `out(outLen + frame, 0.0f)`
- `timeStretch(const std::vector<float>& in, double rate, int sampleRate = 44100)`
- `win(frame)`

### src/vocoder.h
- `MelBank(int sampleRate, int nFft, int nMels) : sr_(sampleRate), nfft_(nFft), nmels_(nMels)`
- `bins()`
- `buf((size_t)nfft, 0.0f)`
- `c((size_t)nMels + 2)`
- `forward(std::vector<std::complex<float>>& a)`
- `frameGain(nFrames, 1.0f)`
- `fromMel(const std::vector<float>& melLog, int iters = 40)`
- `inverse(std::vector<std::complex<float>>& a)`
- `mag(nFrames, std::vector<float>((size_t)bins, 0.0f))`
- `melToWave(const MelBank& bank, const std::vector<std::vector<float>>& melFrames, int hop, int glIters = 40, co)`
- `mels()`
- `nfft()`
- `norm(n, 0.0f)`
- `num((size_t)nmels_, 0.0f), den((size_t)K, 1e-9f)`
- `out((size_t)nmels_, 0.0f)`
- `out(n, 0.0f)`
- `phase(nFrames, std::vector<float>((size_t)bins, 0.0f))`
- `sampleRate()`
- `sm(x)`
- `target((size_t)nmels_)`
- `toMel(const std::vector<float>& mag)`
- `w((float)std::cos(ang), (float)std::sin(ang))`
- `win((size_t)nfft)`
- `wk(1)`
- `x((size_t)K, 1e-4f)`

### src/voice.h
- `applyVoice(const VoicePreset& v, tts::VoiceParams& p)`
- `voiceByName(const std::string& n)`

### src/wav.h
- `buf(n)`
- `readWav16(const std::string& path, std::vector<float>& out, int& sr)`
- `writeWav16(const std::string& path, const std::vector<float>& pcm, int sr)`

### src/zh_pinyin.h
- `zhCharCount()`
- `zhCharIndex()`
- `zhLookupPinyin(const std::string& hz, std::string& py)`
- `zhNormalizePinyin(const std::string& py)`
- `zhPinyinCount()`
- `zhPinyinGroups()`
- `zhPinyinList()`
- `zhPinyinVec()`

### src/zhtext.h
- `g2p(const std::string& text)`
- `isHanChar(const std::string& ch)`
- `utf8Chars(const std::string& s)`

## 命令行工具 tools/*.cpp

### tools/bench.cpp
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`

### tools/compare.cpp
- `buf((size_t)kNfft, 0.0f)`
- `centers((size_t)kMel + 2)`
- `cosine(const std::vector<float>& a, const std::vector<float>& b)`
- `cost(N, std::vector<float>(M, 1.0f))`
- `dp(N, std::vector<float>(M, 1e9f))`
- `fb((size_t)kMel, std::vector<float>((size_t)half + 1, 0.0f))`
- `feat((size_t)kMel, 0.0f)`
- `fft(std::vector<std::complex<float>>& a)`
- `hzToMel(double hz)`
- `len(N, std::vector<int>(M, 0))`
- `loadWav(const char* path, Wav& out)`
- `main(int argc, char** argv)`
- `melFrames(const std::vector<float>& x)`
- `melToHz(double m)`
- `w((float)std::cos(ang), (float)std::sin(ang))`
- `win((size_t)kFrame)`
- `wk(1)`

### tools/ease_test.cpp
- `glideTone(const vx::Bezier& curve, double fromHz, double toHz, double glideMs, double holdMs)`
- `main(int argc, char** argv)`

### tools/humanity_test.cpp
- `glide(double humanity, double fromHz, double toHz, double glideMs, double holdMs)`
- `main()`

### tools/klatt_vowels.cpp
- `main(int argc, char** argv)`
- `synth(fs, p)`

### tools/kt_ai.cpp
- `apply(std::vector<float>& mel)`
- `estimateF0(const std::vector<float>& x)`
- `f0(n, 0.f)`
- `load(const char* path)`
- `main(int argc, char** argv)`
- `melFlat((size_t)T * vx::Mel128::kMels)`
- `v(n)`
- `z((size_t)K, 0.f), h((size_t)H, 0.f), o((size_t)K, 0.f)`

### tools/kt_bend.cpp
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `phones(toks.begin(), toks.end())`
- `synth(fs, tts::synth_detail::MakeKlattParams(vp))`

### tools/kt_demo.cpp
- `arena(256 * 1024)`
- `main(int argc, char** argv)`
- `synth(voice, arena.data(), arena.size())`

### tools/kt_diff.cpp
- `eps((size_t)dm.K)`
- `estimateF0(const std::vector<float>& x)`
- `f0(n, 0.f)`
- `load(const char* p)`
- `main(int argc, char** argv)`
- `melFlat((size_t)Tf * vx::Mel128::kMels, 0.f)`
- `nz(0.f, 1.f)`
- `predict(const std::vector<std::vector<float>>& z, size_t idx, const std::vector<float>& cond, int t, float* )`
- `rng(123)`
- `v(n)`
- `xx((size_t)IN), hh((size_t)H)`
- `z(Tf, std::vector<float>((size_t)dm.K))`
- `zo(Tf, std::vector<float>((size_t)dm.K, 0.f))`

### tools/kt_dsl.cpp
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `phonemeToIpa(const std::string& ph)`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`

### tools/kt_f0.cpp
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`

### tools/kt_full.cpp
- `arena(512 * 1024)`
- `main(int argc, char** argv)`
- `synth(voice, arena.data(), arena.size())`

### tools/kt_line.cpp
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `synth(fs, tts::synth_detail::MakeKlattParams(vp))`

### tools/kt_lint.cpp
- `main(int argc, char** argv)`
- `readFile(const char* p)`

### tools/kt_lua.cpp
- `air(44100.0)`
- `buf(1024)`
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `l_instrument(lua_State* L)`
- `l_phrase(lua_State* L)`
- `l_save(lua_State* L)`
- `l_set(lua_State* L)`
- `l_tone(lua_State* L)`
- `l_voice(lua_State* L)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `mixInto(State& st, const std::vector<float>& seg, double atSec, bool sequential)`
- `out(n, 0.0f)`
- `perfProbeMs()`
- `renderPhrase(const std::string& text, double durMs, double glideMs)`
- `renderTone(double hz, double durSec, int program, double attack, double decay, double sustain, double release, )`
- `rng((unsigned)(program * 7919 + 13))`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`
- `uni(-1.0, 1.0)`

### tools/kt_multi.cpp
- `buf(220)`
- `f(lyrPath)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `mix((size_t)(totalSec * 44100.0) + 220, 0.0f)`
- `pcm(nFrames * 220, 0.0f)`
- `renderTrack(const std::vector<vx::MidiNote>& notes, const std::vector<std::string>& lyrics, const std::string& v)`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`

### tools/kt_nsf.cpp
- `estimateF0(const std::vector<float>& x)`
- `f0(n, 0.0f)`
- `main(int argc, char** argv)`
- `mapped(T, 0.0f)`
- `melFlat((size_t)T * vx::Mel128::kMels)`

### tools/kt_phrase.cpp
- `airLayer(44100.0)`
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`

### tools/kt_say.cpp
- `arena(512 * 1024)`
- `main(int argc, char** argv)`
- `synth(params, arena.data(), arena.size())`

### tools/kt_sf2.cpp
- `buf(block * 2)`
- `main(int argc, char** argv)`
- `mono(pcm.size() / 2)`
- `noteToHz(const std::string& s)`

### tools/kt_sing.cpp
- `breath(kSR)`
- `buf((size_t)kNfft, 0.0f)`
- `buf(220)`
- `c((size_t)kMel + 2)`
- `computeMel(const std::vector<float>& x)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `fb((size_t)kMel, std::vector<float>((size_t)half + 1, 0.0f))`
- `fft(std::vector<std::complex<float>>& a)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `midiToHz(int m)`
- `parseMelody(const std::string& s)`
- `residual(kSR)`
- `synth(kSR, tts::synth_detail::MakeKlattParams(vp))`
- `w((float)std::cos(ang), (float)std::sin(ang))`
- `win((size_t)kNfft)`
- `wk(1)`

### tools/kt_siren.cpp
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `phones(toks.begin(), toks.end())`
- `synth(fs, tts::synth_detail::MakeKlattParams(vp))`

### tools/kt_tone.cpp
- `buf(220)`
- `f1(nFrames), f2(nFrames), f3(nFrames), b1(nFrames), b2(nFrames), b3(nFrames), av(nFrames), af(nFrames),)`
- `main(int argc, char** argv)`
- `major(nFrames)`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`
- `toneCurve(int tone, float u)`

### tools/kt_vowel_test.cpp
- `frames(100, fr)`
- `main(int argc, char** argv)`
- `s(fs, p)`

### tools/kt_whisper.cpp
- `breath(44100.0)`
- `buf(220)`
- `f1(n), f2(n), f3(n), b1(n), b2(n), b3(n), av(n), af(n), ah(n), nasal(n), fnp(n), fnz(n), fcf(n), accent)`
- `main(int argc, char** argv)`
- `major(n)`
- `synth(44100.0f, tts::synth_detail::MakeKlattParams(vp))`
- `whisperPhrase(const std::string& ipa, const tts::VoiceParams& vp, double baseHz, bool heavy)`

### tools/kt_zh.cpp
- `arena(512 * 1024)`
- `main(int argc, char** argv)`
- `synth(voice, arena.data(), arena.size())`

### tools/main.cpp
- `main(int argc, char** argv)`
- `synth(fs)`

### tools/make_demo.cpp
- `arena(512 * 1024)`
- `main(int argc, char** argv)`
- `renderLine(const std::string& ipa, const std::string& voiceName)`
- `synth(params, arena.data(), arena.size())`
- `toIpa(const std::string& lang, const std::string& text, vx::G2PPhrase& g2p)`

### tools/mkdict.cpp
- `f(in)`
- `main(int argc, char** argv)`
- `s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>())`

### tools/mkpin.cpp
- `f(argv[1])`
- `f(argv[2])`
- `main(int argc, char** argv)`
- `toneFold(const std::string& s, int& tone)`
- `utf8Of(uint32_t cp)`

### tools/rt_test.cpp
- `bank(sr, nfft, nMels)`
- `buf((size_t)nfft, 0.0f)`
- `f0(mels.size(), 0.0f)`
- `loadWav(const char* path, std::vector<float>& out, int& sr)`
- `mag((size_t)bank.bins())`
- `main(int argc, char** argv)`

### tools/stretch_test.cpp
- `loadWav(const char* path, std::vector<float>& out, int& sr)`
- `main(int argc, char** argv)`

### tools/vox_diff.cpp
- `C((size_t)m * m, 0.0), buf((size_t)m)`
- `Vk((size_t)K * m)`
- `W1((size_t)IN * H), b1((size_t)H, 0.f)`
- `W2((size_t)H * K), b2((size_t)K, 0.f)`
- `Zo((size_t)n * K), Zr((size_t)n * K)`
- `a1(W1.size(), LR), ab1(b1.size(), LR), a2(W2.size(), LR), ab2(b2.size(), LR)`
- `beta(T_STEPS), alpha(T_STEPS), abar(T_STEPS)`
- `gW1(W1.size()), gb1(b1.size()), gW2(W2.size()), gb2(b2.size())`
- `load(const char* p, Data& d)`
- `main(int argc, char** argv)`
- `mu((size_t)m, 0.0)`
- `muF((size_t)m)`
- `nd(0.0, 1.0)`
- `nd(0.f, 0.1f)`
- `nz(0.f, 1.f)`
- `order(n)`
- `rng(11)`
- `rng(7)`
- `step(const std::vector<float>& g)`
- `topEigen(const std::vector<double>& C, int m, int K, std::vector<double>& vecs, std::vector<double>& vals)`
- `ut(0, T_STEPS - 1)`
- `x((size_t)B * IN), h((size_t)B * H), o((size_t)B * K), y((size_t)B * K)`
- `xx((size_t)IN), hh((size_t)H), oo((size_t)K), yy((size_t)K)`

### tools/vox_train.cpp
- `C((size_t)m * m, 0.0)`
- `Vk((size_t)K * m)`
- `W1((size_t)K * H), b1((size_t)H, 0.0f)`
- `W2((size_t)H * K), b2((size_t)K, 0.0f)`
- `Zo((size_t)n * K), Yz((size_t)n * K)`
- `aW1(W1.size(), LR), ab1(b1.size(), LR), aW2(W2.size(), LR), ab2(b2.size(), LR)`
- `buf((size_t)m)`
- `gW1(W1.size()), gb1(b1.size()), gW2(W2.size()), gb2(b2.size())`
- `h((size_t)B * H), out((size_t)B * K), dh((size_t)B * H)`
- `hv((size_t)H)`
- `loadDataset(const char* path, Dataset& ds)`
- `main(int argc, char** argv)`
- `mu((size_t)m, 0.0)`
- `muF((size_t)m)`
- `nd(0.0, 1.0)`
- `nd(0.0f, 0.2f)`
- `order(n)`
- `rng(0)`
- `rng(1234)`
- `step(const std::vector<float>& g)`
- `topEigen(const std::vector<double>& C, int m, int K, std::vector<double>& vecs, std::vector<double>& vals)`
- `v((size_t)m), w((size_t)m)`
- `x((size_t)B * K), y((size_t)B * K)`

## Klatt 核心

### third_party/klatt-tts/include/tts/config.h
- `DefaultVoiceParams()`
- `DumpVoiceConfig(const std::string& path, const VoiceParams& vp)`
- `LoadVoiceConfig(const std::string& path, VoiceParams& vp)`
- `Lookup(const std::string& ipa)`

### third_party/klatt-tts/include/tts/klatt.h
- `EnsureLfShape(float rd)`
- `KlattSynth(float sample_rate, const KlattParams& params)`
- `LfDeriv(float phase)`
- `NextNoise()`
- `Render(const std::vector<SynthFrame>& frames, int samples_per_frame)`
- `RenderFrame(const SynthFrame& cur, const SynthFrame& nxt, int samples_per_frame, float* out)`
- `Reset()`
- `SetBandpass(float freq_hz, float q, float sample_rate)`
- `SetParams(float freq_hz, float bw_hz, float sample_rate)`
- `Step(float x)`

### third_party/klatt-tts/include/tts/phonemes.h
- `DefaultPhoneTable()`
- `LookupPhone(const std::string& ipa)`

### third_party/klatt-tts/include/tts/synth_internal.h
- `BuildSegments(const char* const* phones, int n_phones, const VoiceParams& vp, Segment* out, int max_out)`
- `BuildSegments(const std::vector<std::string>& phones, const VoiceParams& vp)`
- `CountFrames(const std::vector<Segment>& segs, float dur_scale)`
- `FillParamTracks(const std::vector<Segment>& segs, const VoiceParams& vp, float dur_scale, bool question, ParamTracks)`
- `FrameAt(const ParamTracks& t, size_t i)`
- `MakeKlattParams(const VoiceParams& vp)`
- `SmoothAsym(float* v, size_t n, float attack_ms, float release_ms)`
- `SmoothBidir(float* v, size_t n, float tau_ms)`
- `SmoothFwd(float* v, size_t n, float tau_ms)`

### third_party/klatt-tts/include/tts/synth_stream.h
- `ArenaBytes(size_t count, size_t align)`
- `ArenaFloats(size_t count)`
- `ArenaReset()`
- `BeginIpa(const char* ipa, const StreamOptions& opts)`
- `BeginPhones(const std::vector<std::string>& phones, const StreamOptions& opts)`
- `BeginText(const char* text, const StreamOptions& opts, const g2p::Lexicon* overrides = nullptr)`
- `Read(float* out, int max_samples)`
- `RenderNextFrame()`
- `done()`
- `sample_rate()`
- `total_samples()`
