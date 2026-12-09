# AI / Audio-Analysis Research: Open-Source Candidates

Searched GitHub on 2026-12-09. **Nothing here is integrated yet** (spec Rule 8). Stars and last-push
dates are from the GitHub API on that day. "Weights" is the licence of the trained model files,
which often differs from the code licence and is what matters for a commercial product.

Integration path for all models: export to ONNX in Python (offline, dev-only), run with ONNX Runtime
(MIT, CPU execution provider) on background threads in C++. Nothing runs on the audio thread.

## Recommended shortlist

| Need (spec) | Project | Code | Weights | Fit | Notes |
|---|---|---|---|---|---|
| Beats, downbeats, BPM (7.1) | [CPJKU/beat_this](https://github.com/CPJKU/beat_this) (518, 2026-05) | MIT | **MIT** (stated in README) | **Best candidate** | State-of-the-art beat + downbeat tracker (ISMIR 2024), no DBN post-processing needed. ~78 MB "final" models, "small" variants for CPU. Pure PyTorch, should export to ONNX (spectrogram front end done in C++). README warns some training data is copyrighted: assess, but weights are explicitly MIT. |
| Song sections: intro/verse/chorus/bridge/outro + beats/tempo (7.2) | [mir-aidj/all-in-one](https://github.com/mir-aidj/all-in-one) (899, 2024-05) | MIT | Trained on Harmonix Set: **confirm with authors** before commercial use | Strong, but heavier | Predicts beats, downbeats, tempo, functional segment boundaries and labels in one model. Uses Demucs stems as input (costly on an i3). Same lab researches real DJ-mix transitions (mir-aidj/djmix-dataset, transition-analysis). |
| Stem separation (7.6, MIX-17) | [facebookresearch/demucs](https://github.com/facebookresearch/demucs) (10.4k, **archived**) / [adefossez/demucs](https://github.com/adefossez/demucs) | MIT | **Unclear / likely non-commercial** (author: MusDB research-only data; htdemucs_6s "likely CC-NC") | Quality best-in-class; licence risk | C++/ONNX port: [sevagh/demucs.onnx](https://github.com/sevagh/demucs.onnx) (MIT). Do not ship Demucs weights commercially without clearance. |
| Stem separation (alt.) | [deezer/spleeter](https://github.com/deezer/spleeter) (28.6k, 2026-10) | MIT | MIT (pretrained models distributed with the MIT project) | Commercially safest | Older and lower quality than Demucs, but fast on CPU (2/4/5 stems). Good optional "stems" feature for low-end PCs. |
| Stem separation (alt.) | [sigsep/open-unmix-pytorch](https://github.com/sigsep/open-unmix-pytorch) (1.5k) | MIT | UMX-L weights CC BY-NC-SA (verify per model) | Reference | |
| Stem training / many models | [ZFTurbo/Music-Source-Separation-Training](https://github.com/ZFTurbo/Music-Source-Separation-Training) (1.7k), [nomadkaraoke/python-audio-separator](https://github.com/nomadkaraoke/python-audio-separator) (1.5k) | MIT | per-model, mostly community-trained | Research | Useful to train our own permissively-licensed model later. |
| Mood / genre / free-text tags (7.4, 8.1) | [LAION-AI/CLAP](https://github.com/LAION-AI/CLAP) (2.4k) | CC0-1.0 | check per checkpoint | Good | Audio-text embeddings: zero-shot mood/genre ("uplifting Bollywood party"), track similarity for selection, and NL set requests (spec Part 11) without a cloud LLM. |
| Genre / mood tags (alt.) | [jordipons/musicnn](https://github.com/jordipons/musicnn) (726, 2023) | ISC | ISC | OK, dated | Small CNN tagger (MagnaTagATune / MSD tags). |
| Beats (alt.) | [mjhydri/BeatNet](https://github.com/mjhydri/BeatNet) (543) | CC-BY-4.0 | CC-BY-4.0 | OK with attribution | Real-time/online beat + downbeat tracking: useful for live re-sync. |
| Key detection (7.3) | [mixxxdj/libkeyfinder](https://github.com/mixxxdj/libkeyfinder) (185) | **GPL-3.0** | n/a (DSP) | Not for closed source | Proven in DJ software; GPL forces our app to GPL. Recommendation: implement our own chroma + key-profile (Krumhansl/Temperley/EDMA-style) detector in C++ (small, well documented) and later train a small CNN key model. |
| General MIR toolbox | [MTG/essentia](https://github.com/MTG/essentia) (3.8k) | **AGPL-3.0** | models mostly **CC BY-NC-ND** | Reference only | Excellent algorithms and pretrained models, but licences block commercial closed-source use without an MTG commercial licence. |
| General MIR toolbox | [CPJKU/madmom](https://github.com/CPJKU/madmom) (1.8k) | BSD | **CC BY-NC-SA 4.0** | Reference / research only | Classic beat/downbeat/key models; weights are non-commercial. |
| Python prototyping | [librosa/librosa](https://github.com/librosa/librosa) (9.8k) | ISC | n/a | Dev tooling | Feature extraction and experiments in the Python research workspace. |
| Evaluation | [craffel/mir_eval](https://github.com/craffel/mir_eval) | MIT | n/a | Dev tooling | Standard metrics for beats, key, segments: our analysis benchmark. |
| Onset / tempo DSP | [aubio/aubio](https://github.com/aubio/aubio) (3.8k) | GPL-3.0 | n/a | Avoid | GPL. |
| Time-stretch | [Signalsmith-Audio/signalsmith-stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) (616, 2026-10) | MIT | n/a | **Use in M1** | Header-only C++ polyphonic pitch/time; permissive. [breakfastquay/rubberband](https://github.com/breakfastquay/rubberband) is higher quality but GPL or paid. |
| Reference DJ app | [mixxxdj/mixxx](https://github.com/mixxxdj/mixxx) (7.5k) | GPL-2.0+ | n/a | Study only | Read for ideas (beatgrid editing, sync). Do not copy code into a closed-source app. |
| AI DJ prior art | [kckDeepak/AI-DJ-Mixing-System](https://github.com/kckDeepak/AI-DJ-Mixing-System) (67) | MIT | n/a | Low | Small Python project; useful only as a sanity check of ideas. |

## Proposed AI feature plan

1. **M2 analysis pipeline (CPU-only, i3-friendly):** Beat This! (small model) for beats/downbeats ->
   BPM, beatgrid, phrase boundaries (every 8/16/32 bars) with confidence; our own C++ key detector;
   RMS/spectral-flux energy curve; vocal activity from a lightweight model or Spleeter 2-stem run
   in the background (optional, resource-aware).
2. **Sections:** start with all-in-one if the weights licence is clarified; otherwise a self-trained
   segmenter on beat-synchronous features (novelty + label classifier), validated with mir_eval.
3. **Selection and transition brain (M3+):** deterministic, explainable scoring (spec 8.7 weights)
   over the analysis profile + CLAP embeddings for mood/genre similarity. No LLM in the loop for mixing.
4. **Stems (M4):** Spleeter first (licence-clean), Demucs only if weights are licensed/retrained.

## Licence red flags to remember

* Code licence != weights licence (Demucs, madmom, Essentia, Open-Unmix).
* GPL/AGPL code (libkeyfinder, aubio, Essentia, Rubber Band, Mixxx) cannot be linked into a
  closed-source build.
* JUCE itself is AGPLv3 unless a commercial JUCE licence is held.
