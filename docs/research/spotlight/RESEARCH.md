# Soul Spotlight: research (12 December 2026)

Soul Spotlight is the machine-learning dialogue denoiser planned for v1.7.7 (user, 12 December 2026): a separate plugin, built from an open model that we improve, with DaVinci Resolve's Voice Isolation (Fairlight) as the reference. This note is research only. The design note, mockup and model choice come after it, each approved by the user.

Sources are linked inline. Benchmarks run by a vendor (Audo, Cleanvoice) are marked as such: they rank their own product first, but their numbers for the other tools are still useful.

## 1. What Resolve's Voice Isolation is

- **Controls.** An on/off switch and one Amount knob (0-100 %), on a track (Track FX) or a clip. Studio edition only. Resolve 19 added a separate **Dialogue Separator** with three levels: dialogue, background and ambience ([DaVinci Resolve Club, Nov 2026](https://davinciresolveclub.com/voice-isolation-vs-dialogue-leveler/)).
- **How it sounds** (users; there are no published measurements):
  - Natural at moderate amounts. Production Expert found it "on a par with" Waves Clarity Vx at 100 %, and a commenter heard Clarity as "an intense gate" next to Resolve's natural result ([Production Expert, 2023](https://www.production-expert.com/production-expert-1/davinci-resolve-voice-isolation-tested)). A Reddit user preferred it to RX's Dialogue Isolate (RX 10 era).
  - At high amounts: "too tinny, a bit too much out of a can", and it lowers the level. Documentary editors mostly use **10-50**, keeping some background so the voice doesn't sound canned ([Blackmagic forum](https://forum.blackmagicdesign.com/viewtopic.php?t=181281)).
  - Faults reported: a short silence when playback starts, before it "kicks in" (its state starts empty); clicks when long clips are cached (older versions); confused by background voices (Production Expert's park test).
- **What to copy:** the one big Amount knob, the natural sound at 10-50 %, and the Dialogue Separator's voice / background / ambience levels. **What to beat:** the start-up dropout, the canned tone at high amounts, and competing voices.

## 2. The paid tools, ranked

**Production Expert's blind listening vote, 2025** (eight pro plugins, four clips, each set by ear to its best; [results](https://www.production-expert.com/production-expert-1/dialogue-noise-reduction-shootout-2025-the-results)). Rank per clip, and the sum (lower is better):

| Plugin | AC + reverb | Reversing beeper | Cicadas | Traffic + reverb | Sum |
|---|---|---|---|---|---|
| Hush Pro | 1 | 5 | 5 | 1 | 12 |
| Accentize dxRevive Pro | 2 | 7 | 1 | 2 | 12 |
| iZotope RX Dialogue Isolate | 3 | 2 | 4 | 3 | 12 |
| CEDAR Voice EX2 | 4 | 4 | 2 | 4 | 14 |
| Supertone Clear | 5 | 1 | 8 | 6 | 20 |
| SpectraLayers Unmix Noisy Speech | 6 | 3 | 6 | 8 | 23 |
| Waves Clarity Vx Pro | 7 | 6 | 7 | 5 | 25 |
| Acon Extract: Dialogue | 8 | 8 | 3 | 7 | 26 |

No tool wins everything, so the sound of each depends on the noise. Nick Lear's RX 11 shootout says the same: RX kept the voice's tone best on one clip, Adobe Enhance Speech won another, and the generative restorers (Enhance Speech, dxRevive) were "spoiled by artifacts" on a third ([ProVideo Coalition](https://www.provideocoalition.com/izotope-rx-11-shootout/)). Resolve wasn't in either test. From section 1 it sits with Clarity Vx and RX, not above Hush Pro or dxRevive.

## 3. Open models against paid ones, measured

**Audo's benchmark (vendor-run, Nov 2026,** [page](https://audo.ai/guides/ai-speech-enhancement-benchmark)**).** Part A: 100 clips of Dolby's UNIVERSE set (16 kHz, 41 of them reverberant). Part B: 24 clips at 48 kHz.

| Tool | Type | WER change vs raw (A) | DNSMOS OVRL (A) | Close-mic noise, 48 kHz (B): PESQ / ESTOI | Room echo (B): DNSMOS / ESTOI |
|---|---|---|---|---|---|
| Unprocessed | | 0 | 2.27 | 2.22 / 0.892 | 2.03 / 0.334 |
| **DeepFilterNet3 (open)** | mask + deep filter | **+0.9 pp** | 2.86 | **3.33 / 0.933** | 2.66 / 0.442 |
| Audo Remove noise (paid) | mask | +8.5 pp (100 %), -2.8 (80 %) | 2.70 | 3.34 / 0.946 | 2.27 / 0.345 |
| Audo Audio enhancer (paid) | generative | -0.4 pp | 3.16 | 2.67 / 0.854 | **3.35 / 0.671** |
| Adobe Enhance Speech v2 (paid) | generative | +0.1 pp | 3.08 | | |
| Cleanvoice Studio Sound 4.1 (paid) | generative | -1.5 pp | **3.35** | | |
| Auphonic Studio Voice (paid) | generative | +3.3 pp | 3.21 | | |
| ElevenLabs Voice Isolator (paid) | neural isolator | +6.8 pp | 3.11 | | |
| Descript Studio Sound (paid) | generative | +8.4 pp | 3.24 | | |
| RNNoise (open) | small GRU mask | +2.2 pp | 2.47 | 2.50 / 0.895 | 2.19 / 0.338 |

(WER: word error rate from speech recognition, so it counts words damaged or lost. PESQ and ESTOI compare with the clean recording; DNSMOS predicts a listener's score without one. Part A's paid-tool rows come from Cleanvoice's own study, joined by Audo.)

What this says:
1. **On noise with a close mic, DeepFilterNet3 already equals the best paid mask** (PESQ 3.33 against 3.34, and the highest DNSMOS on 48 kHz noise, 3.39). The free model isn't far behind there.
2. **It keeps words better than several paid tools** (+0.9 pp against ElevenLabs' +6.8 and Descript's +8.4). Generative tools sound clean but sometimes change or drop words.
3. **Reverb is the big gap.** On room echo the mask models barely help (ESTOI 0.44), and the generative restorers double it (0.67). The paid plugins that won Production Expert's reverb clips (Hush Pro, dxRevive) also remove reverb.
4. **Research says the same** (Interspeech 2025 URGENT challenge, 32 systems, seven kinds of damage; [paper](https://arxiv.org/html/2505.23212v1)). The winner was purely discriminative (a mask-type model). A purely generative system won every no-reference score and listener MOS (3.69) but was last on fidelity: speaker similarity 0.47 against 0.76, SDR -12 dB. **Generative models sound good and can change the voice or the words**: a risk in post-production, where the words are the product.

## 4. The open candidates

| Model | Licence (code / weights) | Rate, latency | Size, CPU | Notes |
|---|---|---|---|---|
| **DeepFilterNet3** ([repo](https://github.com/Rikorose/DeepFilterNet)) | MIT or Apache-2.0, code and weights | 48 kHz native; 10 ms hop, 2-frame lookahead, about 40 ms | 2.1 M params, 0.35 GMAC/s; real-time on one core | The most-used open model; ONNX exports exist; an attenuation limit (`atten_lim_db`) works as an Amount knob. Training needs its Rust data loader (HDF5 datasets). |
| **DPDFNet** ([repo](https://github.com/ceva-ip/DPDFNet), [paper](https://arxiv.org/html/2512.16420v1)) | Apache-2.0 | 8, 16 and 48 kHz ("hr") models; causal | DPDFNet-4: 2.8 M params, 2.36 GMAC/s (6.7x DFN3) | DFN2 plus dual-path RNN blocks and a loss against over-attenuation. On its 12-language low-SNR set: PESQ 2.82 against DFN3's 2.45, DNSMOS OVL 3.10 against 2.96. ONNX and TFLite. Dec 2025, active. |
| **FastEnhancer** ([repo](https://github.com/aask1357/fastenhancer)) | MIT | 48 kHz models (Feb 2026), causal, 14.7 ms | Medium: 0.51 M params | ICASSP 2026. PyTorch training code (easier on Windows than DFN's). A dependency-free int8 C runtime exists: [faster-enhancer.c](https://github.com/kdrkdrkdr/faster-enhancer.c) (MIT; 0.069 real-time factor on one Apple M2 core, PESQ 3.05 on VoiceBank-DEMAND 48 kHz, 3.3x faster than ONNX Runtime). |
| **Hush** ([model](https://huggingface.co/weya-ai/hush)) | Apache-2.0 (weights) | **16 kHz only**, causal | 1.8 M params | DFN3 retrained with a competing speaker in 60 % of examples. Shows the recipe for background voices; the model itself is too narrow-band for us. |
| GTCRN ([repo](https://github.com/Xiaobin-Rong/gtcrn)) | MIT | 16 kHz | 0.02 M params | Tiny; clearly worse (PESQ 2.00 on DPDFNet's set). Not a candidate. |
| Sidon ([repo](https://github.com/sarulab-speech/Sidon), [paper](https://arxiv.org/html/2509.17052v1)) | MIT code; weights to check | 16 kHz in, 48 kHz out; offline | Large (speech features + DAC decoder) | Generative restorer: noise, reverb and bandwidth. A candidate for an offline "Restore" mode later, not the live plugin. |
| LavaSR ([repo](https://github.com/ysharma3501/LavaSR)), Resemble Enhance ([repo](https://github.com/resemble-ai/resemble-enhance)), ClearerVoice ([repo](https://github.com/modelscope/ClearerVoice-Studio)) | Apache-2.0 / MIT / Apache-2.0 code; weights and training data to check | offline | Medium to large | Restoration and bandwidth extension; possible teachers (section 6) or an offline mode. |

A repository's licence doesn't always cover its weights or the data they were trained on, so each chosen model's weights and data get checked before use. Data marked non-commercial (EARS, WHAM!, DAPS) stays out of anything we ship, since the releases are public.

**Short list:** DeepFilterNet3 (the safe base), DPDFNet-4 at 48 kHz (the better denoiser if its CPU fits), FastEnhancer-Medium 48 kHz (the cheapest, and the easiest to train on Windows). All three run in real time on a CPU, as a plugin must: a host gives a plugin no GPU.

## 5. How Spotlight gets close to the paid tools

The gap is mostly **reverb, competing voices and non-stationary noise**, not plain noise. In order of payoff for the work:

1. **Around the model (no training).**
   - Amount as an attenuation limit, plus Resolve-style separate **Voice / Noise / Ambience** levels. A mask model gives the noise as input minus voice; ambience needs the dereverb training in item 2.
   - A gain floor and smoothing on the mask, so high amounts don't sound "canned".
   - Pre-roll when playback starts (run the model on the lookahead buffer before output), so there's no dropout like Resolve's.
   - A larger lookahead for post work (more frames ahead, reported with `setLatencySamples`); DFN's 2 frames are for calls.
2. **Fine-tuning with better training examples**, the main step:
   - **Reverb:** convolve clean speech with room responses and train towards the direct sound plus early reflections (about 50 ms), so the model learns dereverb.
   - **Competing voices and music:** Hush's recipe, a background speaker in part of the examples (12-24 dB under), plus music beds.
   - **Band-limited input:** low-pass part of the examples, as FastEnhancer did, so phone or lavalier audio isn't treated as noise.
   - **DPDFNet's over-attenuation loss**, so quiet consonants survive (the cicadas problem).
3. **Teacher and student.** Run a large, licence-clean, offline model (a "teacher") over real noisy dialogue, the user's clips included, and train the small live model to copy it. This brings some of the big model's quality into a plugin that runs in real time. Paid tools' outputs are **not** used for training: their terms generally forbid it (each would need checking), and it would copy their work.
4. **Later, optional:** an offline Restore mode with a generative model (Sidon-type) for reverb-heavy or phone audio, with its word-changing risk explained in the manual.

## 6. Evaluation: how we'd test

- **Material:** the user's dialogue clips (`fancy-plugs-private`), VoiceBank-DEMAND 48 kHz test set (CC BY 4.0, clean references), and a reverberant set made from clean speech and public room responses.
- **Numbers:** PESQ and ESTOI (with references), DNSMOS and SIGMOS (without; SIGMOS sees the full band), log-spectral distance at 48 kHz, speaker similarity, and word error rate from an open speech recogniser (catches lost words). CPU as Phase 2.1 §0.4 says: five runs, the median, the ratio to Soul Comp.
- **Listening:** the Phase 6 method: a screen, then a blind ABX and preference. **The Resolve reference** needs Resolve Studio: the same clips exported through Voice Isolation at 25, 50 and 100. Paid plugins' free trials could be rendered the same way, for listening only.

## 7. Running this on the user's PC without trouble

The PC: RTX 3050 Ti Laptop (4 GB of graphics memory), i7-12650H, 16 GB of RAM with about 4 GB free in normal use, about 41 GB free on C:. Claude Code itself was once stopped for low memory, so:

- **One job at a time, in the foreground of its own script.** No background watchers, monitors or polling. A long job writes a log and stops itself; it's checked once when it ends or when the user asks.
- **Graphics memory:** these models are 0.5-3 M parameters, so fine-tuning fits in 4 GB: mixed precision (fp16), batches of 4-8 three-second examples, and gradient accumulation for a larger effective batch. The script caps PyTorch at about 3 GB (`torch.cuda.set_per_process_memory_fraction`), leaving room for Windows.
- **System memory:** 1-2 data-loader workers, examples read from disk as needed (never the whole set in RAM), no pinned memory. The script pauses itself if free RAM falls under 1.5 GB. No WSL: it reserves up to half the RAM by default.
- **Heat:** a laptop GPU has no settable power limit (`nvidia-smi` shows none here). The script checks the GPU temperature between steps and pauses above 83 °C; sessions of 1-2 hours with checkpoints, so stopping loses nothing; the laptop on mains power and raised for airflow.
- **Disk:** full datasets run to hundreds of GB, so fine-tuning uses a 30-60 hour subset stored as FLAC (about 10-20 GB) in `fancy-plugs-private`, or on an external drive. PyTorch with CUDA takes about 3 GB more, in its own virtual environment, removable afterwards.
- **Evaluation runs** (models over clips) run on the CPU or the GPU one model at a time, clip by clip, and free memory between models.

## 8. Decisions for the user (next step)

1. **Which models go into the shoot-out:** DeepFilterNet3, DPDFNet-4 (48 kHz) and FastEnhancer-Medium (48 kHz) (recommended), run on your clips and scored as in section 6.
2. **Resolve Studio:** do you have it, so we can render the Voice Isolation reference? If not, its trial or the paid plugins' trials.
3. **The PyTorch environment** (about 3 GB) and a 10-20 GB training subset: on C:, or on an external drive?
4. **Scope of v1.7.7:** the live denoiser with Voice / Noise / Ambience (recommended); the offline Restore mode later.

**Answers so far (user, 12 December 2026):** (2) Resolve, not Studio, so there's no Voice Isolation render to compare with; the paid plugins' trials stand in as the reference, with section 1's reports for Resolve. (3) The PyTorch environment and the training data go on an external drive. (1) The shoot-out covers DeepFilterNet3, DPDFNet-4 and FastEnhancer-Medium. (4) v1.7.7 is the live denoiser; the offline Restore mode comes later. **Controls: one or two knobs, three at most** (user): the users are videographers who get the sound right on set and want little time in post, not music mixers. **Controls decided** (user, 12-13 December 2026): **preferred, one knob called Focus** (0-50 % removes noise, then echo comes in towards the top; the balance behind it set by presets). The fallback is two knobs, Clean (noise) and Room (echo), if the tests show echo needs its own control. A further knob (for example Keep voices) only if the tests show it's needed: Focus plus that one, or Clean, Room plus that one, never more than three. Everything else is automatic (level kept as Focus rises, no canned sound, no start-up dropout, band-limited input). The shoot-out on the user's clips decides between one and two.

**Trials for the reference renders (checked 13 December 2026, Windows unless noted):** iZotope RX 12 (Dialogue Isolate; the plugins fully working in trial, the editor's export off, about 10 days per iZotope's download page, a Reddit user reports 30), Accentize dxRevive (7 days, every Accentize product), Waves Clarity Vx and Vx Pro (7 days), CEDAR VoicEX 2 (14 days; two knobs, voice and noise, close to Spotlight's aim), Acon Extract:Dialogue 2 (free trial, no card). Supertone Clear: a trial is mentioned by buyers; length not confirmed. Hush Pro: 21 days, but Mac only (a .dmg, AAX AudioSuite for Pro Tools), so not on the user's PC.

**The user's clips are all wireless lavalier recordings** (13 December 2026), which is Spotlight's main use. A lav sits close to the mouth, so these clips have plenty of background noise but little room echo; echo test material is made by convolving the clean parts of the lav recordings with public room responses, or from a camera or phone track recorded at the same time. Lav-specific faults join the training list: clothing rustle, wireless dropouts and compander pumping, and the chest-mic tone (which must not be treated as noise).
