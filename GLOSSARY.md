# Glossary

Use these words in the code, UI, tests, and documentation.

| Term | Meaning |
| --- | --- |
| **World** | The grid, timing and tuning, and the authored sound and FX settings. |
| **Patch** | The authored world saved to disk. It excludes moving pulses and live operator state. |
| **Cell** | One position on the grid. It is empty or holds one operator. |
| **Operator** | A placed cell that creates, routes, changes, or observes pulses. ADD, MULT, MOD, EVERY, and RANDOM are **value-changing operators**. |
| **Pulse** | One moving value with a **color**, a **trig** flag, a grid position and a heading. It moves one cell per tick. The code calls value, color and trig together a **signal**. |
| **Value** | One character on the 0–Z scale: 0–9 then A–Z, 0 to 35. Arithmetic wraps around it. |
| **Color** | Green, purple, blue, yellow, red or pink. It means nothing by itself: a block's settings decide what it changes. SOURCE and the **painters** (PAINT, CYCLE and SPLASH) choose it; nothing else changes it. |
| **Setting** | One row of a block's menu: a value, and the color it **listens** to, if any. |
| **Listen** | A setting that listens to a color takes the value of every pulse of that color that reaches its block, from any side. The pulse is used up, except at NOTE and CONTROL. |
| **TRACK** (as a value) | The NOTE has no value of its own and uses its track's knob. |
| **Trig, filled, outline** | A pulse with trig is drawn **filled** and plays a note. One without is an **outline** and only sets its value for later notes. The menu calls them PLAYS and SILENT. |
| **Held value** | What pulses have left in a NOTE's settings. Stop restores the written ones. |
| **Engine** | How a track makes its sound: FM, STRING, MODAL, CHORD or NOISE. Any track can use any of them. Chosen on the SOUND page. |
| **Macro** | TIMBRE, MORPH, HARMO or DECAY: one value that changes a lot of the sound at once. Each engine reads it its own way. |
| **Notch** | Two small marks on a side that takes value inputs. Shown on the selected operator and on connected sides. |
| **Heading** | A pulse's travel direction, or TURN's current output direction: north, east, south, or west. |
| **Mounting** | The orientation set with X. It fixes an operator's output, data inlet and side inputs. NOTE has none. |
| **Data input** | The side opposite the mounting direction. A pulse entering here is processed. For an east-mounted operator, this is the west side. TURN takes data from every side but its arrow; NOTE from every side. SOURCE discards data arrivals. |
| **Output** | The direction where processed data leaves: the mounting direction. FORK also emits a branch, and GATE sends low values to its branch instead. An arrival from the mounting direction (the front) is discarded. NOTE passes a pulse on in its own heading, or keeps it. |
| **Branch** | The side output of FORK, GATE, SWITCH and SORT, right or left of the mounting. |
| **Value input** | Either side perpendicular to the mounting on SOURCE, ADD, MULT, MOD, COUNT, EVERY, RANDOM, CHANCE, or DELAY, and the side opposite the branch on GATE and SWITCH. A pulse entering it is consumed and its value, whatever the color, sets that operator's live parameter; on SWITCH it **toggles** the position instead, whatever its value. |
| **Parameter** | A setting such as ADD's amount, RANDOM's range, or GATE's threshold. The code calls it the main number: the one L1/R1 and side inputs change. |
| **Option** | An either/or setting: NOTE's PULSE (PASS or KEEP), the ELSE branch (R or L) of GATE and SWITCH, and MEET's NEED (1 or 2). |
| **Held pulse** | A pulse waiting inside a DELAY. It counts as a pulse: panic clears it. |
| **Authored value** | The saved parameter. L1/R1 edits it and the live value together. |
| **Live value** | The parameter currently used by the simulation. A value input can change it without changing the authored value. |
| **Modulation** | A pulse changing a live setting: through a color it listens to, or through a value input. |
| **SET / NUDGE** | An operator's SIDE setting. SET (default) makes a value input replace the live value; NUDGE adds the value to it, wrapping around the range. SWITCH has neither: it toggles. |
| **Position** | SWITCH's live route, FWD or BRANCH. The authored position is where Stop returns it. |
| **Span** | DRUNK's setting: the walk's positions are 0 to SPAN−1, 1 to Z. |
| **Coincidence** | Two or more data pulses reaching one MEET on the same tick. |
| **Count limit** | COUNT's editable wrap size, 1 to Z. Its current count is separate runtime state and is the number revealed by Y. |
| **Tick** | One simulation step, equal to one sixteenth note at the current tempo. |
| **Gate** | The default length of a note as a percentage of one tick. A NOTE can override it with a fixed number of ticks. |
| **Track** | One of four shared instruments: an engine, its settings and its place in the mix. The code calls it a part. |
| **Reference machine** | A built-in example world, such as `melody` or `feedback`. |

Facing east:

```text
          value input
               ↓
data input → operator → output
               ↑
          value input
```

The operator's mounting rotates these ports. TURN, MEET and NOTE are the exceptions: the three non-front sides of TURN and MEET are all data inputs, and NOTE takes data from every side. Empty cells pass pulses straight through from any direction. TURN, FORK and NOTE have no value inputs; FORK discards side arrivals.

## Operators

| Operator | Role |
| --- | --- |
| **SOURCE** | Emits its value (0 by default) in its color at its period. Side inputs change the live period. An incoming 0 sets the period to one tick. |
| **TURN** | Sends data from any side but its arrow out through the arrow. It has no parameter. If several arrive in one tick, the last in N/E/S/W order wins. |
| **FORK** | Sends data forward and to its selected left or right branch. |
| **GATE** | Sends data forward when its value is at least the threshold, otherwise to its branch. |
| **ADD / MULT / MOD** | Add, multiply, or take the remainder using a live parameter, wrapping past Z. |
| **PAINT** | Gives data pulses its color and keeps their value. TRIG keeps them filled or outlined as they were (KEEP), or makes all of them PLAYS or SILENT. A value input picks the color, going round all six. |
| **CYCLE** | Gives each data pulse the next of COLORS colors, starting at FROM and going round. |
| **SPLASH** | Gives each data pulse one of COLORS colors at random, starting at FROM. |
| **SORT** | Sends data of its color to its branch (SIDE OUT) and all other data forward. A value input opposite the branch picks the color. |
| **BEAT** | Fills HITS of every STEPS data pulses, spread evenly from the first, and makes the others outlines. |
| **COUNT** | Replaces each data value with a counter from 0 to its live limit minus 1. The limit is 1 to Z; either side can change it. |
| **EVERY** | Passes every Nth data pulse and consumes the others. |
| **CHANCE** | Passes each data pulse with probability N out of Z, so Z always passes, and consumes the others. |
| **DELAY** | Holds each data pulse 1 to Z ticks, then sends it forward; first in, first out. |
| **RANDOM** | Replaces data with an integer from 0 to N−1. Its **range parameter** N is 1 to Z. |
| **NOTE** | Triggers a note on its track or MIDI channel, then passes the pulse on in its own heading (PASS) or absorbs it (KEEP). Its settings decide what each color changes, and a pulse's trig whether it plays. Pitch is a scale degree. |
| **MEET** | Combines the data pulses that arrive on one tick from its back and both sides into one pulse forward: SUM, MAX, MIN or DIFF (largest minus smallest). NEED 1 lets a lone pulse through; NEED 2 fires only on a coincidence. It has no value inputs and no memory between ticks. |
| **DRUNK** | A random walk. Each data pulse moves its position by a random step of up to its live STEP either way, reflected inside its SPAN (0 to SPAN−1), and leaves with its value plus the position. Stop returns the position to the middle of the span. |
| **SWITCH** | Sends data forward or to its branch, according to its position. A pulse on its value input flips the position. |
| **CONTROL** | Moves the knobs of the DELAY, the REVERB or one track, each from its own color. 0 to Z covers a knob's whole range, and every pulse continues unchanged. |
| **Plate** | The shared reverb: a modulated plate whose DECAY runs from 0.5 s to 20 s. **FREEZE** (DECAY Z) holds the tail and lets nothing new in. |
| **Delay mode** | PING-PONG (repeats alternate left and right), STEREO (repeats stay where the track is panned) or TAPE (wobble, saturation, and a time change that bends pitch). TIME is a tempo-synced division. |
| **Solo** | X on the MIX or SOUND page: only that track sounds. Live only, never saved. |

Use **value-changing operator** for ADD, MULT, MOD, COUNT, RANDOM and DRUNK. Use **modulation** only for a pulse changing a live setting.
