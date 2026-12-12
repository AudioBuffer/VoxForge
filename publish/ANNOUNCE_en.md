# VoxForgeSynth 101 — an open-source singing synthesizer that also does voice conversion

A formant synthesizer written from scratch in C++. Single binary, runs offline, ~95× realtime on a phone CPU.

## What it does

- Sing from pinyin / Mandarin / Cantonese lyrics with male, female, child voices
- Terminal piano-roll editor (WASD to move, space to place notes)
- Voice conversion: any vocal → target timbre, keeps the original delivery and phrasing
- Imports UTAU / OpenUtau projects (.ust / .ustx)
- Ships with a 0.1.0-beta TUI

## Under the hood

- 10-stage cascade formant synth, LF / Rosenberg glottal models
- 59 phonemes including Cantonese (ɵ / y / ɐ) and stop codas
- No neural inference at runtime — pure DSP
- Voice conversion via LPC source-filter decomposition + WSOLA time-domain pitch shifting

## Links

https://github.com/AudioBuffer/VoxForge

MIT licensed.

## Demos

(attach audio here)
