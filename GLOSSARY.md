# Glossary

Use these words in the code, UI, tests, and documentation.

| Term | Meaning |
| --- | --- |
| **World** | The grid and its global tempo, gate, root, scale, and seed. |
| **Patch** | The authored world saved to disk. It excludes moving pulses and live operator state. |
| **Cell** | One position on the grid. It is empty or holds one operator. |
| **Operator** | A placed cell that creates, routes, changes, or observes pulses. ADD, MULT, MOD, EVERY, and RANDOM are **value-changing operators**. |
| **Pulse** | A moving signed integer with a grid position and travel heading. It moves one cell per tick. |
| **Heading** | A pulse's travel direction, or TURN's current output direction: north, east, south, or west. |
| **Mounting** | The orientation set with X. It fixes an operator's output, data inlet and side inputs. OUTPUT has none. |
| **Data input** | The side opposite the mounting direction. A pulse entering here is processed. For an east-mounted operator, this is the west side. TURN takes data from every side but its arrow; OUTPUT from every side. SOURCE discards data arrivals. |
| **Output** | The direction where processed data leaves: the mounting direction. FORK also emits a branch, and GATE sends low values to its branch instead. An arrival from the mounting direction (the front) is discarded. OUTPUT passes a pulse on in its own heading, or keeps it. |
| **Branch** | FORK's and GATE's side output, right or left of the mounting. |
| **Value input** | Either side perpendicular to the mounting on SOURCE, ADD, MULT, MOD, COUNT, EVERY, RANDOM, CHANCE, or DELAY, and the side opposite the branch on GATE. A pulse entering it is consumed and sets that operator's live parameter. |
| **Parameter** | A setting such as ADD's amount, RANDOM's range, or GATE's threshold. FORK's branch and OUTPUT's MIDI channel are manual parameters. |
| **Option** | A manual on/off setting: OUTPUT's PULSE (PASS or KEEP) and GATE's ELSE branch (R or L). |
| **Held pulse** | A pulse waiting inside a DELAY. It counts as a pulse: panic clears it. |
| **Authored value** | The saved parameter. L1/R1 edits it and the live value together. |
| **Live value** | The parameter currently used by the simulation. A value input can change it without changing the authored value. |
| **Modulation** | A value-input pulse changing a live parameter. |
| **Count limit** | COUNT's editable wrap size, 1–128. Its current count is separate runtime state and is the number revealed by Y. |
| **Tick** | One simulation step, equal to one sixteenth note at the current tempo. |
| **Gate** | The duration of a MIDI note as a percentage of one tick. It is a world setting. |
| **Reference machine** | A built-in example world, such as `melody` or `feedback`. |

Facing east:

```text
          value input
               ↓
data input → operator → output
               ↑
          value input
```

The operator's mounting rotates these ports. TURN and OUTPUT are the exceptions: TURN's three non-arrow sides are all data inputs, and OUTPUT takes data from every side. Empty cells pass pulses straight through from any direction. TURN, FORK and OUTPUT have no value inputs; FORK discards side arrivals.

## Operators

| Operator | Role |
| --- | --- |
| **SOURCE** | Emits value 0 at its period. Side inputs change the live period. |
| **TURN** | Sends data from any side but its arrow out through the arrow. It has no parameter. If several arrive in one tick, the last in N/E/S/W order wins. |
| **FORK** | Sends data forward and to its selected left or right branch. The branch is a manual parameter. |
| **GATE** | Sends data forward when its value is at least the threshold, otherwise to its branch. |
| **ADD / MULT / MOD** | Add, multiply, or take the nonnegative remainder using a live parameter. |
| **COUNT** | Replaces each data value with a counter from 0 to its live limit minus 1. The limit is 1–128; either side can change it. |
| **EVERY** | Passes every Nth data pulse and consumes the others. |
| **CHANCE** | Passes each data pulse with probability N%, 0–100, and consumes the others. |
| **DELAY** | Holds each data pulse 1–16 ticks, then sends it forward; first in, first out. |
| **RANDOM** | Replaces data with an integer from 0 to N−1. Its **range parameter** N is 1–128, not 0–128. |
| **OUTPUT** | Requests a MIDI note from the data value, then passes the pulse on in its own heading (PASS) or absorbs it (KEEP). Its channel is manual. |

Use **value-changing operator** for ADD, MULT, MOD, COUNT, and RANDOM. Use **modulation** only for a pulse changing a live parameter through a value input.
