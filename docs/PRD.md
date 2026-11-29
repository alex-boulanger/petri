# GEN-BRICK — Product Requirements Document

**Version:** 1.0 (POC)  
**Status:** Ready for implementation  
**Target:** TrimUI Brick running NextUI  
**Product type:** Standalone generative USB MIDI sequencer  
**Working name:** GEN-BRICK

## 1. Product vision

Turn the TrimUI Brick into a small, dedicated instrument for generative MIDI composition. GEN-BRICK generates a repeating monophonic melody, gradually mutates it, and sends MIDI notes to an external synthesizer through the Brick's USB host port.

The experience should feel like an 8-bit music instrument with the functional, performance-oriented interface of an Elektron device: immediate, readable, tactile, and focused.

This is a proof of concept, not a general-purpose sequencer or a custom firmware distribution.

## 2. POC objective

Prove the complete workflow on real hardware:

1. Launch GEN-BRICK as a native NextUI `.pak` from the existing SD card.
2. Connect a class-compliant USB MIDI synthesizer to the rear USB host port.
3. Start a generated melody and hear it on the external synthesizer.
4. Adjust the generation parameters during playback and hear the pattern evolve.
5. Freeze the pattern, stop playback, and exit safely to NextUI.

Prioritize a reproducible build, reliable MIDI output, clean timing, and a single usable screen over feature breadth. No firmware flashing, kernel replacement, or alternative SD card should be required.

## 3. Scope

### In scope (P0)

- Native NextUI Tools Pak for the TrimUI Brick (`tg5040` target).
- One monophonic MIDI track, one output device, one MIDI channel.
- One generative mode: **MUTATION** (a repeating pattern with probabilistic per-step regeneration).
- Internal tempo and fixed sixteenth-note resolution.
- 1–16 steps; notes quantized to a selected scale; rests supported.
- Live parameter editing, manual regeneration, mutation lock, transport, panic.
- One-screen pixel-art UI with physical button navigation.
- USB MIDI output discovery, connection status, and safe handling of disconnection.
- Desktop development build with a mock MIDI backend; deterministic engine tests.
- Reproducible cross-build and Pak packaging; practical deployment to the existing SD card.

### Explicitly out of scope

- Multiple tracks, polyphony, chords, alternative generation algorithms, Euclidean sequencing, step editing, song mode, scenes, project saving, preset management.
- Audio synthesis, audio input, effects, CC automation, MIDI input, external synchronization, MIDI Clock output, MIDI transport messages, USB MIDI gadget/device mode, Bluetooth MIDI.
- Device-selection menus, custom themes, LED integration, touch input, network features in the instrument.
- A custom OS, kernel patches, firmware modifications, or a new launcher.

Do not implement these features speculatively. The POC should be small enough to replace or extend once validated.

## 4. User experience

The instrument opens directly on its only screen. It generates an initial pattern, remains stopped, and displays MIDI connection status. Once a supported MIDI output is connected, START begins playback at step 1. The user adjusts MUTATE and DENSITY to move between stable loops and evolving phrases, presses Y to freeze a pattern, and presses X to explicitly generate a replacement. All controls are accessible without submenus.

If no output is present, the UI remains usable for editing and generation; hardware playback is disabled until an output is available. The desktop mock backend may simulate a connected output and log events, but does not synthesize audio.

## 5. Musical engine

### 5.1 Pattern model

- Store a fixed array of 16 steps and an active length of 1–16.
- A step contains a non-negative scale degree or `-1` for a rest.
- Each generated note uses one of the degrees of the selected scale, uniformly distributed. No octave jumps or weighted harmony in the POC.
- Store degrees, not absolute MIDI note numbers. Resolve pitch at playback time.
- For scale changes, map an existing degree using `degree % scale.size()`; do not rewrite the pattern.
- MIDI note calculation: `12 * (octave + 1) + root + scale[degree % scale.size()]`. Use the convention C4 = MIDI 60. Root is a semitone offset from C; octave identifies the root's octave. Notes must remain in the valid MIDI range.
- Each step spans one sixteenth note. The track is strictly monophonic.

### 5.2 Parameters

| Parameter | Range / options                         | Default | Edit increment |
| --------- | --------------------------------------- | ------- | -------------- |
| TEMPO     | 40–200 BPM                              | 120     | 1 BPM          |
| LENGTH    | 1–16 steps                              | 16      | 1 step         |
| DENSITY   | 0–100%                                  | 65%     | 5%             |
| MUTATE    | 0–100%                                  | 15%     | 5%             |
| GATE      | 10–90% of step duration                 | 50%     | 5%             |
| ROOT      | C, C#, D, D#, E, F, F#, G, G#, A, A#, B | C       | 1 semitone     |
| SCALE     | Minor, Major, Dorian, Minor Pentatonic  | Minor   | 1 option       |
| OCTAVE    | 2–6                                     | 4       | 1 octave       |
| MIDI CH   | 1–16                                    | 1       | 1 channel      |

Fixed velocity: 100. No velocity parameter. Numeric parameters clamp at their bounds; root and scale may wrap. Mutation lock defaults to off. Playback defaults to stopped.

Scale intervals in semitones:

| Scale            | Intervals            |
| ---------------- | -------------------- |
| Minor (natural)  | 0, 2, 3, 5, 7, 8, 10 |
| Major            | 0, 2, 4, 5, 7, 9, 11 |
| Dorian           | 0, 2, 3, 5, 7, 9, 10 |
| Minor Pentatonic | 0, 3, 5, 7, 10       |

### 5.3 Generation and mutation

Use a simple seeded pseudorandom number generator. This mode is inspired by the Turing Machine's musical behavior; it is not a literal shift-register emulation.

```text
sample_step(params, rng):
    if rng.chance(params.density):
        return rng.uniform_int(0, scale_size(params.scale) - 1)
    return REST

generate(pattern, params, rng):
    for i in 0..15:
        pattern[i] = sample_step(params, rng)

mutate(pattern, params, rng):
    if params.locked:
        return
    for i in 0..params.length-1:
        if rng.chance(params.mutation):
            pattern[i] = sample_step(params, rng)
```

- Generate all 16 backing steps on startup and on manual GEN, even if the active length is shorter. Changing length exposes or hides existing steps; it does not implicitly regenerate them.
- Play the initial loop before the first automatic mutation. Mutate at each subsequent cycle boundary, not on every step.
- MUTATE is the probability that an active step is resampled per cycle. It affects both rhythm (note/rest) and pitch. There is exactly one mutation control.
- DENSITY is the probability that a newly sampled step is a note. It is not a guaranteed count of active notes and does not immediately rewrite existing steps.
- A resampled step may coincidentally retain its old value. At MUTATE = 100%, every active step is resampled, not necessarily visibly changed.
- At MUTATE = 0% or with LOCK active, the stored pattern does not mutate automatically.
- Manual GEN works even with LOCK active; lock suppresses automatic mutation only.
- Highlight changed steps by comparing stored values before and after generation/mutation, not by marking all resampling attempts.
- Use injectable seeds for tests. Normal app startup may use a nondeterministic seed. Do not use global RNG state.

### 5.4 Live-edit semantics

| Action                | Effective time / behavior                                                                                |
| --------------------- | -------------------------------------------------------------------------------------------------------- |
| START while stopped   | Play immediately from step 1 of the current pattern; do not mutate first.                                |
| START while playing   | Stop and release the currently sounding note immediately. Preserve the pattern.                          |
| X / GEN               | Generate immediately while stopped; while playing, queue one replacement for the next cycle boundary.    |
| Y / LOCK              | Toggle immediately; the current lock state governs the next automatic mutation.                          |
| LENGTH                | Apply immediately while stopped; otherwise at the next cycle boundary.                                   |
| DENSITY / MUTATE      | Affect subsequent generation or mutation operations.                                                     |
| ROOT / SCALE / OCTAVE | Apply to the next Note On. Do not retune an already sounding note.                                       |
| TEMPO                 | Apply from the next step boundary without restarting the pattern.                                        |
| GATE                  | Apply to the next Note On; an already scheduled Note Off keeps its deadline.                             |
| MIDI CH               | Release any active note on its original channel before switching; use new channel from the next Note On. |
| B / PANIC             | Stop playback, release active note, send MIDI cleanup, clear queued GEN, reset playhead.                 |
| MENU / exit           | Stop, clean up MIDI, close resources, and return to NextUI.                                              |

At a cycle boundary, apply the pending length first, then perform queued GEN **or** automatic mutation (never both at the same boundary), then play step 1. Multiple GEN presses before a boundary coalesce into one request. On ordinary Stop, apply any queued length and GEN immediately so the stopped screen reflects the requested changes. A pending GEN is cancelled on Panic or disconnection. The cycle counter starts at 1 on playback start and increments once per completed loop.

## 6. MIDI and timing

### 6.1 Transport and note lifecycle

- Primary target: standard USB MIDI class-compliant hardware via the rear USB host port.
- Preferred backend: ALSA RawMIDI; enumerate actual output-capable endpoints instead of hardcoding `hw:1,0,0`.
- Support one output. With multiple endpoints, select the first available by a documented stable ordering; no device chooser for this POC. Display the selected endpoint name if available and log its identifier.
- Send standard MIDI Note On and Note Off. Convert the displayed MIDI channel 1–16 to wire channel 0–15.
- Maintain the exact active note and channel, including when parameters change.
- A rest emits no Note On. Release any previous active note before another Note On.
- On Stop, Panic, exit, output failure or disconnect, clear scheduled events and release tracked notes where transport is still reachable. Panic/exit should additionally send CC 123 (All Notes Off) and CC 120 (All Sound Off) on the used channel(s), best effort.
- Physical USB disconnection cannot deliver Note Off. Report the disconnect, stop the engine, and attempt cleanup after reconnection before accepting a new START. Never resume automatically.
- Do not send MIDI Clock, Start, Stop or other real-time synchronization messages in this POC; transport is local.

### 6.2 Timing requirements

- Internal step duration: `60 / (BPM * 4)` seconds. At 120 BPM a step is 125 ms, a 16-step loop is 2 seconds, and 50% gate is 62.5 ms.
- Use a monotonic clock and absolute step deadlines, with fractional time retained where needed. Do not implement timing by chaining relative sleeps or counting rendered frames.
- Sequencer scheduling runs independently of SDL rendering. The scheduler owns MIDI I/O, active note state, and pattern mutation.
- Schedule Note Off at `step_start + gate * step_duration`. Process due Note Off before a coincident Note On.
- If a scheduling overrun spans steps, release the active note, skip expired steps rather than emitting a burst of late Note Ons, and resume on the next valid deadline. Log overruns outside the hot path.
- Avoid allocations, logging I/O, unbounded waits and expensive work in the scheduling hot path. MIDI failures must not block the UI indefinitely. Use bounded/nonblocking I/O where supported.
- Do not require real-time kernel patches, elevated scheduler privileges or CPU tuning. Measure first.

## 7. Interface and visual design

### 7.1 Design direction

**8-bit pixel aesthetic × Elektron instrument UI.** Use bitmap type, sharp geometry, high contrast, compact parameter blocks, and clear transport feedback. No gradients, rounded cards, animated transitions, simulated knobs, or decorative chrome.

Proposed logical canvas: **512 × 384**, rendered at integer 2× scale on the Brick's expected 1024 × 768 display. Validate the actual NextUI display path and orientation in M0. Use nearest-neighbor texture scaling and pixel-aligned coordinates. Desktop preview may scale the logical canvas by integer multiples.

| Role                          | Color     |
| ----------------------------- | --------- |
| Background                    | `#111310` |
| Grid / inactive cells         | `#282D24` |
| Secondary text                | `#758369` |
| Primary phosphor text / notes | `#D4EDAC` |
| Amber accent                  | `#FFB454` |

Use a small, legible, redistributable bitmap font atlas with a license included in the repository. Avoid adding a font rendering dependency if a static atlas is sufficient.

### 7.2 Single-screen layout

```text
+--------------------------------------------------+
| GEN-BRICK_  MUTATION          USB MIDI: CONNECTED  |
| > PLAY     120.0 BPM           CYCLE 003   LOCK - |
|                                                  |
| Bb  . . . . . . . . . . . . . . . .              |
| Ab  . . . . . . . . . . . . # . . .              |
| G   . . . # . . # . . . . # . . . .              |
| F   . . . . # . . . . . . . . . . .              |
| Eb  . . . . . . . # . . # . . . # .              |
| D   . # . . . . . . . . . . . . . #              |
| C   # . . . . . . . # . . . . . . .              |
|     01 02 03 ...                      15 16      |
|                                                  |
| TEMPO 120       LENGTH 16      DENSITY 65%        |
| [MUTATE 15%]    GATE 50%        ROOT C             |
| SCALE MIN       OCTAVE 4        MIDI CH 01        |
|                                                  |
| START:PLAY/STOP   X:GEN   Y:LOCK   B:PANIC         |
| D-PAD:SELECT      L/R:EDIT         MENU:EXIT      |
+--------------------------------------------------+
```

The wireframe is illustrative; implement the layout against the real logical canvas rather than copying the ASCII proportions literally.

- Header: product, mode, connection state, transport, BPM, cycle counter and lock state.
- Pattern grid: one column per step, one row per degree of the selected scale, note markers, rests, inactive steps and playhead. Show pitch labels appropriate to the selected root/scale. Minor pentatonic has five rows, not seven duplicate rows.
- Highlight changed steps in amber for the current cycle (or until the next pattern update when stopped). Distinguish the playhead with an outline so it remains visible over changed notes.
- Parameter panel: 3×3 grid in the order shown. Use inverse video or a strong outline for selection. Indicate pending length or GEN without a modal dialog.
- Footer: concise control legend. Connection errors must be readable without relying on color alone.
- Redraw independently of scheduling; a target of 30–60 FPS is sufficient. No audio visualization.

### 7.3 Physical controls

| Input                            | Action                                                                |
| -------------------------------- | --------------------------------------------------------------------- |
| D-pad                            | Move selection within the 3×3 parameter grid.                         |
| L1 / R1                          | Decrement / increment selected parameter; support held-button repeat. |
| START                            | Play / Stop.                                                          |
| X                                | Generate new pattern.                                                 |
| Y                                | Lock / unlock automatic mutation.                                     |
| B                                | Stop + Panic.                                                         |
| MENU                             | Exit to NextUI using the appropriate platform input/exit path.        |
| A, SELECT, L2, R2, other buttons | Unassigned in POC.                                                    |

Use the existing NextUI/Brick input mapping where possible. Validate actual SDL events and keycodes on the target before finalizing. Trigger transport and action buttons on press edges only; repeat is for parameter editing, not GEN/LOCK/START/PANIC. Proposed repeat behavior: 350 ms initial delay, 100 ms interval. Desktop controls must exercise the same logical actions; document keyboard mapping in README.

## 8. Technical architecture

### 8.1 Stack and bootstrap references

- C++17, SDL2, Linux ARM64/AArch64.
- NextUI `tg5040` toolchain, preferably the published Docker image, with a pinned verified tag or digest once working.
- Makefile as the default developer entry point. Reuse a suitable template's build system if that materially reduces work; keep the public commands below.
- ALSA RawMIDI for target MIDI. Verify headers, link compatibility and runtime availability before adding dependencies. Keep the mock backend free of ALSA requirements.
- Static bitmap font atlas and SDL2 rendering primitives; no UI framework.

Investigate these candidates in order. They are starting points from prior research, **not verified build inputs**:

| Reference                                                                                                                            | Intended use                                                                                 |
| ------------------------------------------------------------------------------------------------------------------------------------ | -------------------------------------------------------------------------------------------- |
| [stefankn/trimui-brick-cpp-template](https://github.com/stefankn/trimui-brick-cpp-template)                                          | Candidate application scaffold, desktop/target build, input and Pak packaging.               |
| [LoveRetro/NextUI](https://github.com/LoveRetro/NextUI) and [build documentation](https://nextui.loveretro.games/development/build/) | Authoritative platform and toolchain references.                                             |
| `ghcr.io/loveretro/tg5040-toolchain`                                                                                                 | Candidate prebuilt cross-compilation image; verify availability, platform and tool versions. |
| [josegonzalez/minui-sample-sdl2-app-pak](https://github.com/josegonzalez/minui-sample-sdl2-app-pak)                                  | Minimal fallback SDL2 Pak scaffold.                                                          |
| [sydilaxe/Trimui-Brick-Resources](https://github.com/sydilaxe/Trimui-Brick-Resources)                                                | Candidate MIDI and hardware examples; validate NextUI compatibility.                         |
| [EUCLIDTRACK](https://github.com/boorch/euclidtrack-pak), [OZMA](https://orumet.itch.io/ozma)                                        | Musical UI and USB MIDI feasibility references, not required dependencies.                   |

Confirm that references exist, inspect their licenses and actual documentation, and reuse only compatible, necessary code. Do not assume a command, filesystem location, library or API from these repositories is valid without checking. If the first template is unsuitable, prefer the smallest known-good NextUI sample. No need to clone or build the entire OS unless required for a specific documented toolchain dependency.

### 8.2 Minimal component boundaries

```text
SDL2 UI / input (main thread)
    | bounded commands / parameter updates
    v
Sequencer + generator + monotonic scheduler (worker thread)
    | MIDI events                         | read-only state snapshots
    v                                     +------------------> UI
MIDI output interface
    |-- Mock/log backend (desktop, tests)
    +-- ALSA RawMIDI backend (Brick)
```

- Keep pure generation, scale mapping and sequencer state transitions independent of SDL2, ALSA and wall-clock time.
- Separate time scheduling from the pure engine sufficiently to inject a fake clock in tests.
- The worker is the single owner of pattern, effective parameters, transport, active note and MIDI backend. UI sends commands and consumes consistent snapshots; no unsynchronized shared mutable state.
- Use simple bounded communication or short, well-defined locking; no elaborate lock-free framework. Critical Stop/Panic/Exit requests must not be silently dropped if a queue is full.
- Handle discovery/retry without blocking playback scheduling or the UI. Keep device-specific behavior behind the MIDI backend.
- Do not add a plugin system, scripting language, database, ECS, audio engine, or generalized multi-track architecture.

### 8.3 Suggested repository layout

```text
GEN-BRICK/
  PRD.md
  README.md
  Makefile
  src/
    main.cpp
    sequencer.hpp
    sequencer.cpp
    midi.hpp
    midi.cpp
    ui.cpp
  tests/
    sequencer_test.cpp
  assets/
    font/
  scripts/
    deploy.sh
  pak/
    launch.sh
  .gitignore
```

Adapt to the verified template if appropriate. Add a Dockerfile only if the published toolchain image needs a minimal extension. Put generated artifacts under `build/` and exclude them from source control. Include license notices for reused code and assets.

### 8.4 Developer workflow

Expose the following commands (or document equivalent wrappers):

| Command       | Expected outcome                                                                                           |
| ------------- | ---------------------------------------------------------------------------------------------------------- |
| `make host`   | Build native desktop executable with mock MIDI.                                                            |
| `make run`    | Launch the desktop preview.                                                                                |
| `make test`   | Run deterministic engine and scheduler tests without a Brick.                                              |
| `make brick`  | Cross-compile using the verified ARM64 toolchain.                                                          |
| `make pak`    | Produce an installable `GEN-BRICK.pak` directory with launch script, binary and required assets/libraries. |
| `make deploy` | Deploy to a user-configured target via a verified available transport, e.g. SSH/SCP.                       |

Manual copy of the Pak to the existing SD card remains a supported fallback. Determine the correct NextUI Tools install directory from the actual platform documentation/installation; do not guess or hardcode a remote path. Make deployment opt-in and configurable, and restrict it to the GEN-BRICK Pak. Do not overwrite unrelated files or modify NextUI. The launch script should resolve its own directory, establish required runtime paths, and exit cleanly.

Document prerequisites, tested toolchain version, build commands, target installation, keyboard controls, USB connection, logs, and known limitations in README. A desktop-only build is not evidence of a working target build.

## 9. Delivery milestones

Complete in order. Each milestone must produce a small, inspectable result before adding the next layer.

| Milestone        | Deliverable                                                                          | Exit criterion                                                                                                 |
| ---------------- | ------------------------------------------------------------------------------------ | -------------------------------------------------------------------------------------------------------------- |
| M0 — Bootstrap   | Verified scaffold/toolchain; minimal SDL2 screen, input event logging, Pak packaging | ARM64 binary and Pak build successfully; user confirms launch, display and buttons on NextUI.                  |
| M1 — MIDI spike  | Minimal output enumeration and deliberate Note On/Off test                           | Connected USB synth plays a test note and releases it on actual Brick hardware. No stuck notes on normal exit. |
| M2 — Engine      | Pure pattern/scale/transport logic, mutation, scheduler, fake clock and mock MIDI    | Automated tests pass; desktop event trace demonstrates correct timing and mutation semantics.                  |
| M3 — Integration | Single-screen UI, button actions, status and complete Pak                            | All P0 controls work in desktop preview and the target Pak; external synth follows the pattern on hardware.    |
| M4 — Validation  | Stability, failure handling, final README and reproducible build                     | Hardware acceptance criteria below pass, or unresolved items are explicitly recorded.                          |

**Hardware gate:** M1 is the principal risk. Do not build the full UI or expand the engine before validating actual USB MIDI output. If the agent has no physical Brick access, prepare M0/M1 artifacts, document exact user-run diagnostics and commands, and report the hardware validation as pending. Do not claim that hardware was tested. Keep the workflow incremental rather than waiting on speculative feature development.

## 10. Acceptance criteria

### 10.1 Automated / desktop

- Identical seed and identical inputs produce identical patterns and event traces within the supported build configuration.
- DENSITY = 0 produces all rests on generation; DENSITY = 100 produces all notes.
- MUTATE = 0 and LOCK preserve the pattern over repeated cycles; MUTATE = 100 resamples all active steps (verify calls with an injectable RNG or equivalent, not that every value changes).
- All emitted notes belong to the selected scale and valid MIDI range; rests emit no Note On; root, octave and scale changes are correct, including switching to the five-degree scale.
- Length 1 and 16 work; length changes, GEN, LOCK and cycle ordering obey section 5.4.
- At 120 BPM, fake-clock step deadlines are 125 ms apart; 50% gate releases notes after 62.5 ms; a simulated overrun does not produce a burst of expired notes.
- Tempo updates preserve phase continuity at step boundaries; long fake-clock runs do not accumulate rounding drift.
- Every Note On has a matching Note Off on the original channel during normal playback, parameter changes, Stop and Panic. Simulate backend errors and reconnect behavior separately.
- UI and mock backend can run without target hardware. All controls are reachable from the desktop keyboard.

### 10.2 Real hardware

- Install and launch the Pak from the existing NextUI card; exit back to the launcher without firmware changes.
- Connect a known class-compliant USB MIDI synthesizer or interface to the rear USB host port; detect the endpoint and hear generated notes.
- Edit all nine parameters while playing. GEN replaces the pattern at the boundary; LOCK stops automatic evolution without interrupting playback.
- Run continuously for at least 30 minutes at a representative tempo, including live edits; no crashes, audible timing stalls, or accumulating tempo drift observed. Log scheduler overruns and measure timing where instrumentation is available; no hard jitter threshold is asserted before measurement.
- Stop, Panic, channel changes, and clean exit release notes correctly. Repeated Play/Stop must not leave stuck notes.
- Disconnect USB during playback: app remains responsive, shows disconnected status, stops, and never resumes automatically. Reconnect and manually restart after cleanup. A note held by a physically disconnected synth may require cleanup on that synth.
- Rebuild from documented prerequisites and produce a fresh working Pak. Record exact NextUI version, device tested and toolchain revision.

## 11. Known risks and unresolved assumptions

| Risk / assumption                                                                   | Mitigation                                                                                                                                                       |
| ----------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Target kernel may lack the required USB MIDI driver or usable ALSA RawMIDI support. | M1 spike first. Inspect `/proc/asound/cards`, `/proc/asound/devices`, `/dev/snd/`, and `amidi -l` if available. Capture logs and actual driver/library failures. |
| Cross-toolchain or library ABI may differ from installed NextUI.                    | Verify image, compiler, sysroot, linked libraries and runtime launch in M0. Pin working revisions.                                                               |
| USB host power, cables and synth compatibility are untested.                        | Test known class-compliant hardware, powered hub or independently powered synth if necessary.                                                                    |
| NextUI input mapping, screen geometry, launcher and exit behavior may differ.       | Probe target behavior in M0; adapt the platform layer and document results.                                                                                      |
| Deployment access may not be configured.                                            | Provide manual Pak installation first; add configurable network deployment only when verified.                                                                   |

No repository, build, hardware or MIDI connection has been independently validated as part of this PRD. The stack, layout, repeat timings, and implementation details are proposed defaults. If an assumption fails, report it with evidence and select the smallest compatible workaround. If MIDI requires a kernel or firmware change, treat that as a POC blocker; do not silently switch OS or expand scope.

## 12. Instructions for the implementation agent

1. Read this PRD and inspect the existing repository before scaffolding. Preserve any existing user code.
2. Verify the candidate scaffold, toolchain, licenses, and NextUI platform details. Reuse the smallest working foundation instead of reinventing build infrastructure.
3. Start with M0, then M1. Keep these deliverables small, including a deliberate MIDI diagnostic that cannot leave a normal test note sounding on successful completion.
4. Run relevant builds/tests after each milestone. Record commands, actual outputs, and any blockers. Distinguish desktop verification, cross-compilation, and real hardware validation.
5. When hardware is unavailable, provide the user with the exact Pak, installation instructions and diagnostic steps needed to validate the current milestone. Do not fabricate test results or require privileged system changes.
6. Once the MIDI gate passes, implement only the defined MUTATION mode and single-screen P0 features. Favor readable code, explicit state transitions and testability over generic abstractions.
7. Keep README and build entry points current. Flag material deviations from this PRD before expanding scope.

**First implementation deliverable:** a reproducibly built minimal SDL2 NextUI Pak with a pixel-aligned screen, working input diagnostics and a standalone MIDI enumeration/Note On/Off spike (or a documented blocker preventing its build). No full sequencer UI or additional generation modes until the hardware path is established.

**Definition of success:** one external synthesizer, one evolving melody, one screen, zero unnecessary features.
