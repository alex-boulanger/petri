# ADR 0005: Plate reverb, delay modes, and MIX / SOUND / FX pages

- **Status:** Accepted and implemented (2026-12-11). Owner validation by ear, and the CPU check on the Brick, are pending.
- **Date:** 2026-12-11
- **Scope:** the audio engine's shared effects and output stage, their settings and CONTROL targets, the save format (v9), the mixer pages and the main menu. The tick contract is unchanged; existing patches produce the same note trace.

## Context

1. **Reverb.** A small Freeverb-style design: four combs of 30–42 ms per channel, feedback 0.78, then two allpasses. Its tail lasted about a second, rang metallically on sustained parts, didn't move, and was narrow (left and right differed by 23 samples). Only its return level could be set.
2. **Delay.** Fixed at a dotted eighth, with a fixed 1.2 kHz low-pass in the loop and nothing to cut the lows, a fixed echo level, and feedback capped at 85%. The feedback already crossed sides, but a centred sound never bounced, because the input was not panned first.
3. **Output stage.** Every sample went through `x / (1 + |x|)`, which is never transparent: 0.3 came out at 0.23. Everything was slightly compressed and distorted, and reverb tails were flattened.
4. **Mixer UI.** The MIX page was a 4×7 grid of percentages with MUTE and MASTER as rows. Left/Right changed part while L1/R1 adjusted, unlike the rest of the app. SOUND used a different layout. FX had two rows. Hints were drawn at scale 3, below the kBody minimum.
5. **Profiling.** ADR 0002 removed the `stress` machine, but the README's Brick audio-profiling run needs it.

The owner asked for a longer, lush reverb, a better delay (ping-pong, echo-like), and MIX, SOUND and FX as separate main-menu entries. They chose a plate, freezing at DECAY 100, and a TAPE mode.

## Decision

### 1. Reverb: a modulated plate

Dattorro's plate (1997), scaled from 29.761 kHz to the device rate.

- **Signal path:** 15 ms pre-delay, an input band-limit, four input diffusers, then a figure-of-eight tank of two halves. Each half has a modulated allpass, a delay, damping, the decay gain and a second allpass.
- **Movement:** the two modulated allpasses move ±16 samples (at 29.761 kHz) on a 0.7 Hz sine, a quarter-cycle apart. That movement is what keeps the tail from ringing metallically.
- **Stereo:** mono in, stereo out from seven taps per side across both halves, so the image is wide.
- **Echoes:** a quarter of the delay's output also goes into the plate, so repeats sit in the room.

| Setting | Range | Meaning |
|---|---|---|
| DECAY | 0–99 → 0.5 s to 20 s (exponential); **100 = FREEZE** | RT60. Freeze sets the tank gain to 1, turns damping off and closes the input, so the tail holds and new sound does not enter. Lowering DECAY releases it. |
| TONE | 0–100 | Dark to bright: tank damping and input bandwidth. |
| LEVEL | 0–100 | Return level (was REVERB RETURN). |

A pulse that sets DECAY to 100 through CONTROL freezes the reverb on the beat.

### 2. Delay: three modes, tempo-synced time

| Setting | Range | Meaning |
|---|---|---|
| MODE | PING-PONG, STEREO, TAPE | **PING-PONG**: the input is summed and enters on the left, and each repeat crosses sides. **STEREO**: each side repeats in place, keeping the source's pan. **TAPE**: stereo with wow (0.55 Hz) and flutter (6.3 Hz), stronger saturation and a darker loop; a time change glides over about 0.25 s, so the pitch bends. |
| TIME | 1/16, 1/8T, 1/8, 1/8., 1/4T, 1/4, 1/4., 1/2 | Synced to tempo. Stored 0–100 like every control, so a CONTROL pulse picks a division. Outside TAPE, a change crossfades between the old and new taps over 50 ms. |
| FEEDBACK | 0–100 | Loop gain `1.25 × value`. Soft saturation in the loop bounds it, so values from about 85 up self-sustain (dub runaway) without blowing up. |
| TONE | 0–100 | One knob for both filters in the loop: low-pass 1.2–12 kHz (×0.6 in TAPE), high-pass 60–600 Hz. Repeats darken and thin as they go, and never get muddy. |
| LEVEL | 0–100 | Echo level (was a fixed 0.54). |

The buffer holds 3 s, a half note at 40 BPM.

### 3. Output stage

A limiter replaces the always-on curve. It is linear up to 0.7 (−3 dBFS), and above that it rounds peaks with `0.7 + 0.3 tanh((|x| − 0.7) / 0.3)`, which never reaches 1. MASTER becomes **OUTPUT** on the FX page.

### 4. Settings, CONTROL targets and the save format

- **Shared targets:** they grow from two to seven, in this order: DELAY TIME, FEEDBACK, TONE, LEVEL, then REVERB DECAY, TONE, LEVEL. Part targets follow at index 7.
- **CONTROL's destination:** it cycles DELAY, REVERB, TONE, PLUCK, DRONE, PERCUSSION.
- **MODE is not a target:** it is a three-way choice, saved as `delay_mode`.
- **Defaults:** PING-PONG, 1/8., feedback 32, tone 50, delay level 55; decay 55 (about 3.9 s), reverb tone 60, reverb level 45.
- **Format 9:** saves `delay_mode` and the seven settings by name.
- **Loading older patches:**
  - The old `delay_feedback` is rescaled ×0.85, keeping the same loop gain as the old 85% cap.
  - `reverb_return` becomes reverb level.
  - The new settings take their defaults.
  - CONTROL params are remapped: 0 becomes FEEDBACK, 1 becomes REVERB LEVEL, and n ≥ 2 becomes n + 5.
- **Solo:** new. It lives in `SoundSettings::solo`, but it is live only: it is not saved, and `==` ignores it. The player therefore checks it separately, so a solo change still reaches the audio thread.

### 5. Menus and pages

- **Main menu:** MIX · SOUND · FX · TEMPO · GATE · ROOT · SCALE · LOAD · PANIC · SETTINGS · EXIT. That is still 11 rows. THEME, INFO STRIP and CONTROLS move to **SETTINGS**.
- **One scheme on every page** (revised 2026-12-14 at the owner's request; first built with L2/R2 for pages and L1/R1 for values):
  - **L1/R1** step through MIX, SOUND and FX.
  - **L2/R2** choose the element: the part on MIX and SOUND, the setting on FX.
  - **Up/Down** choose the row, and **Left/Right** change its value (hold to repeat).
  - **A** mutes and **X** solos the selected part on MIX and SOUND. B goes back.

| Page | Layout |
|---|---|
| MIX | A column per part (PERCUSSION shortened to PERC) and rows LEVEL, PAN, FILTER, DELAY, REVERB drawn as bars, PAN from the centre. The part's name flashes in the accent colour when it plays. MUTE and SOLO show under the name, and parts silenced by mute or someone else's solo are dimmed. A value held by a CONTROL pulse is drawn in the accent colour, with a tick at the saved value. Below the grid: the selection in words, then the buttons. |
| SOUND | The same columns. PRESET names wrap onto two lines; BRIGHTNESS and DECAY are bars. |
| FX | DELAY section (MODE, TIME, FEEDBACK, TONE, LEVEL), REVERB section (DECAY, TONE, LEVEL), then OUTPUT. Bars, plus the value on the right, for example `1/8.`, `3.9 S`, `FREEZE`. |

All text is at kBody or larger.

### 6. Profiling

`stress` returns to the load list, last. It runs TAPE, the longest delay, the longest reverb decay and full levels, so it is the costliest case. The test fixture now reuses it.

## Consequences

- **CPU, host:** a micro-benchmark rendering twelve voices with every effect at full takes under 0.4% of real time on an Apple-silicon Mac, about the same with or without effects. The Brick's Cortex-A53 is much slower. The README's `SPORE_AUDIO_PROFILE=1 … gui stress` run is the real check, and it has not been done yet.
- **Memory:** the delay buffer grows from 1.1 s to 3 s of stereo float, about 1.2 MB at 48 kHz.
- **Sound of old patches:** old patches sound different by design: longer reverb, echoes that bounce, no output curve. Their notes and their CONTROL targets are kept.
- **Tests:**
  - Updated: the delay-time division round-trip, CONTROL groups, and the v8→v9 migration with both a shared and a part target.
  - New checks:
    - a long DECAY still rings after 3 s, while a short one is silent;
    - FREEZE holds its level for 5 s and lets no new sound in;
    - PING-PONG goes left, then right;
    - STEREO stays on the panned side;
    - TAPE at full feedback self-sustains, bounded and finite;
    - the output is linear at normal levels;
    - solo silences other parts and is never compared.
- **Not done:**
  - Per-part delay time.
  - A second reverb character (hall).
  - Shimmer.
  - A delay → reverb send setting (fixed at 0.25).
  - Saving solo.
