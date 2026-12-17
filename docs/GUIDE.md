# Petri guide

- [The idea](#the-idea)
- [Your first patch](#your-first-patch)
- [Values](#values)
- [Buttons](#buttons)
- [Mixing and effects](#mixing-and-effects)
- [Saving](#saving)
- [The blocks](#the-blocks)
- [If something seems wrong](#if-something-seems-wrong)

## The idea

Petri has three ingredients:

- **Blocks** sit on the grid. Each does one small job.
- **Pulses** travel from block to block, one square at a time, in time with the music.
- **Each pulse carries a value.** When it reaches a NOTE block, the value decides how high the note is. Bigger is higher, until it folds back down. Colored pulses change other things: see [Values](#values).

A grid full of blocks is called a **patch**. There's no wrong way to build one: place something, listen, change it.

## Your first patch

This starts from the patch you see the first time you open Petri. To get it back later, open **MENU → PATCHES**, press **R1** for the demos, and load **first**.

**1. Press play.** Press the **right** button below the screen. The block on the left, a SOURCE, sends out pulses. The NOTE block plays each time one arrives, always the same note.

**2. Make it a melody.** With the D-pad, move to the empty square halfway between the two blocks and press **A**. The list of blocks opens. On the top row, MAKE, choose the last one, **DRUNK**, and press **A**.

![The list of blocks, with DRUNK selected](guide/operators.png)

DRUNK wanders: it changes each pulse's number by a small random step. Now the melody drifts up and down.

**3. Speed it up.** Move back to the SOURCE and press **L1** twice. Its number goes from 4 to 2, so pulses leave twice as often.

**4. Change the sound.** Move to the NOTE and press **A**. Go down to the TRACK row and press **right** to go from track 1 to track 2, a plucked string. Press **B** to close.

**5. Add a second sound.** Pulses carry on after the NOTE. Move four squares further right, press **A**, and choose **NOTE** on the SOUND row. Press **A** on it again and set TRACK to **3**. It plays the same melody a moment later, like wind.

![The finished patch: SOURCE, DRUNK and two NOTE blocks](guide/first-patch.png)

**6. Add space.** Open **MENU → MIX**. Press **R2** to pick track 2, go down to **DELAY**, and hold **right**. You'll hear more echo.

**7. Keep it.** Open **MENU → PATCHES**, pick an empty slot and press **X**.

**Try next:** swap DRUNK for another block. Press **A** on it, then choose **CHANGE TYPE**. Or load the demos and change their numbers while they play.

## Values

Every value in Petri is one character: **0 to 9, then A to Z**. 0 is the least and Z is the most. After Z it starts again at 0, so adding 1 to Z gives 0, and adding Z is the same as taking 1 away.

### What a pulse does

Each pulse carries one value and a color. A block decides what each color does to it. A new NOTE starts like this:

| Color | What it changes |
|---|---|
| **Green** | **pitch:** how high the note is |
| **Purple** | **timbre:** 0 is soft and dark, Z is hard and bright |
| **Blue** | **morph:** the shape of the sound, such as where a string is plucked |
| **Yellow** | **harmo:** what the sound is made of, such as wood, glass or metal, or the kind of chord |
| **Red** | **decay:** how long it rings |
| **Pink** | **filter:** 0 is muffled, Z is open |

| Look | What it does |
|---|---|
| **Filled** | plays a note |
| **Outline** | changes the sound without playing; the next notes use it |

A NOTE takes every kind of pulse, from any side.

![Purple and green pulses in the paint demo](guide/values.png)

To choose, open a SOURCE with **A** and set **COLOR**. Green starts filled, and the others start as outlines. **TRIG** switches between PLAYS and SILENT if you want something else.

Four blocks change or use colors:

- **PAINT** gives pulses one color, so a copy of your melody can also control how bright it sounds.
- **CYCLE** gives each pulse the next color.
- **SPLASH** gives each one a random color.
- **SORT** sends one color out of its side, and lets the rest go straight on.

**BEAT** decides which pulses play. Set STEPS to 8 and HITS to 3, and three of every eight pulses are filled, spread evenly. The others become outlines.

Send a pulse into PAINT's side to change the color it gives: 0 is green, 1 purple, 2 blue, 3 yellow, 4 red, 5 pink, then round again.

### Choosing your own colors

Open any block with **A** to see its settings. The square on the left is the color that setting listens to, and a dash means none.

![A NOTE's settings, each with its color](guide/note.png)

- **Left / Right** change the setting.
- **X** changes its color.

Two settings can share a color: put purple on both TIMBRE and DECAY, and one pulse moves both. Any block can do this. Put red on the STEP of a DRUNK, and red pulses change how far it wanders.

**TRACK** as a value means the NOTE uses the sound you set in the MENU. Change it here if you want this one NOTE to differ.

The small marks under the selected block are the colors it listens to. Hold **Y** to see them on every block.

### Back and sides

Pulses in a color the block doesn't listen to follow one rule:

- **Into the back:** the pulse goes through the block and comes out changed.
- **Into a side with two small notches:** the pulse changes the block's own number, and the new number flashes up.

Notches appear on the block you've selected and wherever something is already connected.

### Hear it

Open **MENU → PATCHES** and press **R1** for the demos:

| Demo | What to listen for |
|---|---|
| **rhythm** | outline pitches choose the note, filled purple pulses play it |
| **morph** | blue outlines move the place where a string is plucked |
| **harmo** | yellow outlines change what is struck: string, tube, wood, bell, glass, metal |
| **chord** | one NOTE plays whole chords; yellow changes their shape, blue spreads them out |
| **noise** | wind and rain: purple sets how dense it is, blue how clearly it sings |
| **paint** | a purple copy of the melody makes high notes brighter and longer |
| **warp** | a PAINT that keeps changing color, so one stream does everything |
| **cycle** | one count of seven shared between three colors, so the phrase takes 21 notes to come round |
| **splash** | a random part of the sound changes while the tune stays |
| **sort** | two voices share one path: purple goes down to the bass |
| **beat** | a pulse on every tick, but only some of them play |
| **meet** | two rhythms, and a chord that plays only when they line up |
| **switch** | one melody that moves between bells and bass |

## Buttons

### On the grid

| Button | What it does |
|---|---|
| **D-pad** | move |
| **A** | add a block, or open the one you're on |
| **B** | see the whole map |
| **X** | turn a block to point another way |
| **L1 / R1** | lower or raise the block's number, or change a NOTE's sound; hold to go faster |
| **L2** | undo your last change |
| **R2** | send a pulse by hand (see below) |
| **Hold Y** | show every block's number and colors, and where its pulses go |
| **Hold Y + D-pad** | move in bigger jumps |

### Below the screen

| Button | What it does |
|---|---|
| **Left** | menu |
| **Middle** | stop, and go back to the start |
| **Right** | play or pause |

### On the whole map

The grid is much larger than the screen. On the map, the **D-pad** moves in jumps (hold **Y** for small steps), **A** zooms in where you are, and **B** goes back.

### Sending pulses by hand

While the music plays, press **R2**, then a **D-pad** direction to send a pulse that way from your square. Hold the direction to keep sending. **L1/R1** change its value, and **B** finishes. It's a good way to play along with your patch.

### Moving or deleting a block

Press **A** on the block; the actions are at the bottom, so **Up** gets there fastest. **MOVE** lets you carry it with the D-pad: **A** drops it and **B** cancels. **ERASE** removes it, and **L2** brings it back.

## Mixing and effects

**MENU** has three sound pages, and **L1/R1** switch between them:

- **MIX:** how loud each of the four tracks is, where it sits between left and right, and how much echo and reverb it gets.
- **SOUND:** the engine each track uses, and its character.
- **FX:** the echo (DELAY) and reverb themselves.

![The MIX page](guide/mix.png)

| Button | What it does |
|---|---|
| **L1 / R1** | change page |
| **L2 / R2** | choose a track, or a setting on FX |
| **Up / Down** | choose a row |
| **Left / Right** | change the value |
| **A** | mute the track |
| **X** | solo: hear only that track |

Any track can use any engine:

| Engine | What it sounds like | What HARMO does |
|---|---|---|
| **FM** | electric: round to metallic | the overtones |
| **STRING** | a plucked string | one string, a pair, then stiffer |
| **MODAL** | something struck | the material: string, tube, wood, bell, glass, metal |
| **CHORD** | a whole chord from one NOTE, always in your scale | the kind of chord |
| **NOISE** | wind, rain, ticks | how far apart its two tones are |

DECAY changes them a lot. Short, CHORD stabs and NOISE ticks like a hi-hat. Long, both swell slowly.

Things to try on FX:

- **Freeze the reverb:** turn its DECAY all the way up and whatever is ringing hangs in the air.
- **TAPE echo:** set MODE to TAPE, then change TIME while it plays. The pitch bends like old tape.
- **Endless echo:** turn FEEDBACK above U. It keeps going until you turn it down.

The main menu also has the speed (TEMPO), note length (GATE), and key (ROOT and SCALE).

## Saving

To start from an empty grid, choose **MENU → NEW PATCH**. It also resets the speed, key and mixer.

Petri saves your current patch by itself and brings it back next time.

To keep several, open **MENU → PATCHES**. There are eight slots, each showing a small map of its patch. **A** loads, **X** saves and **Y** erases. If that would lose something, Petri asks you to press again.

Changes you make after saving don't go into the slot until you save again.

## The blocks

They're grouped by what they're for. The list in Petri shows a short description of each one.

| Row | What it's for | Start with |
|---|---|---|
| **MAKE** | start pulses and give them values | SOURCE, DRUNK |
| **ROUTE** | send pulses somewhere else | TURN, FORK |
| **MATH** | do sums on the values | ADD |
| **COLOR** | change pulses' colors, or split them up | PAINT, CYCLE |
| **TIME** | hold pulses back, or choose which ones pass or play | CHANCE, BEAT |
| **SOUND** | play notes and move the mixer | NOTE, CONTROL |

A full page for each block is on its way. Until then, the [glossary](../GLOSSARY.md) explains them all in more technical terms.

## If something seems wrong

- **No sound?** Check that you've pressed play, that the volume is up, and that the sound isn't muted on the MIX page.
- **A block does nothing when a pulse arrives?** Most blocks only work on pulses that come from behind. Press **X** to turn the block. Pulses also disappear at the edge of the map.
- **Too much going on?** **MENU → PANIC** silences everything and clears the pulses. Your blocks stay.
- **Made a mistake?** **L2** undoes it, but only the last change.
