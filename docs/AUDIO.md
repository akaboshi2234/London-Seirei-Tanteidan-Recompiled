# Audio output

**Settings → Audio** has a master volume, a game volume, and a volume for the standalone soundtrack player. The game emits a single stereo SPU mix; the game slider changes both music and effects. There is no separate voice bus. The original Japanese disc has one `MODE2/2352` data track and no CD-DA tracks (verified against both CUE and CHD metadata).

The default keeps the original 44.1 kHz stereo S16 stream. **Enhanced audio (48 kHz)** instead submits a float stream with a 96-tap Blackman-windowed sinc filter and a stereo-linked soft limiter for reconstructed peaks. It cannot undo clipping already present in the original SPU mix. If the device runs at another rate, SDL still converts to the device rate. The enhanced stream requests a 512-frame device period (an existing SDL hint takes precedence) and shortens the software queue; actual latency depends on the backend, device and frame pacing. At a 512-frame/48 kHz device period, the initial silence is 10.67 ms instead of 16.67 ms, plus about 1.09 ms of FIR group delay. These are buffer settings, not measured speaker latency.

The soundtrack player's **Repeat one** uses the sequence's own loop markers in enhanced mode, with a 30 ms crossfade that keeps the stream running. Tracks without suitable markers still use the previous restart behavior. This does not change any in-game loops or timing: the SPU still produces 735 stereo frames per tick, including in battle. The output stage emits 800 frames at 48 kHz for the same tick duration.

Battle speed options (Settings → Gameplay, see [GAMEPLAY.md](GAMEPLAY.md)) also leave this clock untouched: accelerated battle ticks skip the guest sound update and mix no audio, so music and effects keep 1× speed and pitch.

## Local checks

```sh
c++ -std=c++20 -O3 tests/audio_output.cpp -o /tmp/london-audio-test
/tmp/london-audio-test
# Optional A/B benchmark against the original SDL conversion to 48 kHz:
c++ -std=c++20 -O3 -DLONDON_AUDIO_BENCH_SDL tests/audio_output.cpp \
    $(pkg-config --cflags --libs sdl3) -o /tmp/london-audio-test
/tmp/london-audio-test --bench
```

On one Linux host (SDL 3.4.22), converting a 20 kHz synthetic tone to 48 kHz reduced the unwanted 23.9 kHz image from −8.7 dBc (SDL-only) to −90.8 dBc (enhanced mode). Conversion and SDL stream I/O took about 5 vs. 114 µs per 60 Hz block, respectively. DSP tests also check sample count, phase across chunk boundaries, stereo isolation, limiter and filter reset.

With locally prepared game data, `--smoke` checks both stream formats, queue priming, settings persistence and the audio strings in all ten locale files. It captures the Settings tab in en-US, ja-JP and pt-BR. `--verify` also exercises a real sequence loop and checks it wraps at the marker without dropping any output frames.
