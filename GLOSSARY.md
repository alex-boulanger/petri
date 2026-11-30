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
| **Mounting** | The orientation set with X. It fixes an operator's data inlet and its two side inputs. TURN can send data in a different heading without moving these inputs. |
| **Data input** | The side opposite the mounting direction. A pulse entering here is processed. For an east-mounted operator, this is the west side. SOURCE discards data arrivals. |
| **Output** | The direction where processed data leaves. Usually the mounting direction; TURN uses its live heading, and FORK also emits a branch. An arrival from the mounting direction (the front) is discarded. TURN's live output can point toward one of its value-input sides; incoming pulses on that side still set the value. |
| **Value input** | Either side perpendicular to the mounting on SOURCE, TURN, ADD, MULT, MOD, COUNT, EVERY, or RANDOM. A pulse entering either side is consumed and sets that operator's live parameter. |
| **Parameter** | A setting such as ADD's amount, RANDOM's range, or TURN's output heading. FORK's branch and OUTPUT's MIDI channel are manual parameters. |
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

The operator's mounting rotates these ports. TURN keeps its data and value inputs fixed by X; its live heading determines where processed data leaves. Empty cells pass pulses straight through from any direction. FORK and OUTPUT have no value inputs; arrivals at their sides are discarded.

## Operators

| Operator | Role |
| --- | --- |
| **SOURCE** | Emits value 0 at its period. Side inputs change the live period. |
| **TURN** | Sends data in its live heading, which can differ from its fixed data-input axis. |
| **FORK** | Sends data forward and to its selected left or right branch. The branch is a manual parameter. |
| **ADD / MULT / MOD** | Add, multiply, or take the nonnegative remainder using a live parameter. |
| **COUNT** | Replaces each data value with a counter from 0 to its live limit minus 1. The limit is 1–128; either side can change it. |
| **EVERY** | Passes every Nth data pulse and consumes the others. |
| **RANDOM** | Replaces data with an integer from 0 to N−1. Its **range parameter** N is 1–128, not 0–128. |
| **OUTPUT** | Requests a MIDI note from the data value, then passes that value onward. Its channel is manual. |

Use **value-changing operator** for ADD, MULT, MOD, COUNT, and RANDOM. Use **modulation** only for a pulse changing a live parameter through a value input.
