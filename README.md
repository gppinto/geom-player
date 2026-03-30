# G-OM — Geometry Sound Player

A generative audio-visual instrument written in C++ (Qt5 / ALSA).  
An animated geometric shape is drawn on screen — its motion and deformation drive a real-time synthesizer.  
Move the mouse over the shape to deform the geometry and change the sound. No fixed melody, no loop, no pre-recorded sequence.

Part of the [OBE project](https://obesound.weebly.com).

---

## Features

- **Generative synthesis** — one oscillator per shape vertex (polygon, spiral, fractal, circle)
- **Mouse interaction** — three modes: deform, modulate, excite
- **Biquad filter** — lowpass / bandpass / highpass / notch, cutoff driven by shape centroid
- **Effects chain** — feedback delay + Freeverb-style algorithmic reverb
- **Granular processor** — Microcosm-inspired async grain engine (16 grains, 4s capture buffer)
- **Synthesis voices** — kick, hit, brass (sawtooth + LFO + bandpass)
- **Scale quantisation** — 14 scales including pentatonic, modal, whole-tone, dodecaphonic, Tibetan bowl inharmonic
- **Sample player** — load MP3/WAV/FLAC; sample passes through the same filter/delay/reverb chain
- **Chaos control** — randomises oscillator drift and shape motion

---

## Dependencies

```bash
sudo apt-get install qtbase5-dev libqt5widgets5 qtbase5-dev-tools \
                     libasound2-dev libsndfile1-dev
```

---

## Build

```bash
# dr_mp3.h is bundled in include/
make
./geom_player
```

---

## Architecture

```
GeomWindow (QMainWindow)
  └── QSplitter
       ├── Control panel (QScrollArea)
       └── GeomCanvas (QWidget, 60fps)
            └── GeomAudio (ALSA thread, 44100 Hz)
                 ├── Oscillator[]        one per shape vertex
                 ├── BiquadFilter
                 ├── DelayLine           350ms, 40% feedback
                 ├── AlgoReverb          Freeverb-style
                 ├── MicrocosmEffect     async granular
                 ├── KickVoice / HitVoice / BrassVoice
                 └── SamplePlayer
```

**Thread model:** UI thread animates shape and posts an `AudioSnapshot` struct. ALSA thread reads the snapshot and synthesises samples in a blocking write loop. All parameter changes use exponential smoothing to prevent zipper noise.

---

## Controls summary

| Section | Key parameters |
|---|---|
| Geometry | shape type, number of sides (= oscillator count) |
| Frequency | single / sequence mode, Hz values, tempo |
| Oscillator | sine / triangle / sawtooth / square / noise |
| Filter | type, Q, cutoff auto-driven by shape |
| Chaos | drift amount, energy drawing, autonomous motion, freeze |
| Mouse mode | deform / modulate / excite |
| Scale | 14 scales, soft quantisation, bowl mode, base note |
| Effects | delay on/off, reverb on/off, mix levels |
| Voices | kick, hit, brass with individual controls |
| Sample | load file, play/pause/stop, volume |

---

## License

MIT
