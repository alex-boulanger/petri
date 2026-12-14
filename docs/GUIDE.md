# Spore guide

- [The idea](#the-idea)
- [Your first patch](#your-first-patch)
- [Buttons](#buttons)
- [Mixing and effects](#mixing-and-effects)
- [Saving](#saving)
- [The blocks](#the-blocks)
- [If something seems wrong](#if-something-seems-wrong)

## The idea

Spore has three ingredients:

- **Blocks** sit on the grid. Each does one small job.
- **Pulses** travel from block to block, one square at a time, in time with the music.
- **Each pulse carries a number.** When it reaches a NOTE block, the number decides how high the note is. Bigger is higher, until it folds back down.

A grid full of blocks is called a **patch**. There's no wrong way to build one: place something, listen, change it.

## Your first patch

This starts from the patch you see the first time you open Spore. To get it back later, open **MENU → PATCHES**, press **R1** for the demos, and load **first**.

**1. Press play.** Press the **right** button below the screen. The block on the left, a SOURCE, sends out pulses. The NOTE block plays each time one arrives, always the same note.

**2. Make it a melody.** With the D-pad, move to the empty square halfway between the two blocks and press **A**. The list of blocks opens. On the top row, MAKE, choose the last one, **DRUNK**, and press **A**.

![The list of blocks, with DRUNK selected](guide/operators.png)

DRUNK wanders: it changes each pulse's number by a small random step. Now the melody drifts up and down.

**3. Speed it up.** Move back to the SOURCE and press **L1** twice. Its number goes from 4 to 2, so pulses leave twice as often.

**4. Change the sound.** Move to the NOTE and press **A**. The PART row is already selected. Press **right** to go from TONE to PLUCK, then **B** to close.

**5. Add a second sound.** Pulses carry on after the NOTE. Move four squares further right, press **A**, and choose **NOTE** on the SOUND row. Press **A** on it again and set PART to **DRONE**. It plays the same melody a moment later, in a softer, breathier sound.

![The finished patch: SOURCE, DRUNK and two NOTE blocks](guide/first-patch.png)

**6. Add space.** Open **MENU → MIX**. Press **R2** to pick PLUCK, go down to **DELAY**, and hold **right**. You'll hear more echo.

**7. Keep it.** Open **MENU → PATCHES**, pick an empty slot and press **X**.

**Try next:** swap DRUNK for another block. Press **A** on it, then choose **CHANGE TYPE**. Or load the demos and change their numbers while they play.

## Buttons

### On the grid

| Button | What it does |
|---|---|
| **D-pad** | move |
| **A** | add a block, or open the one you're on |
| **B** | see the whole map |
| **X** | turn a block to point another way |
| **L1 / R1** | lower or raise the block's number; hold to go faster |
| **L2** | undo your last change |
| **R2** | send a pulse by hand (see below) |
| **Hold Y** | show every block's number and where its pulses go |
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

While the music plays, press **R2**, then a **D-pad** direction to send a pulse that way from your square. Hold the direction to keep sending. **L1/R1** change the number it carries, and **B** finishes. It's a good way to play along with your patch.

### Moving or deleting a block

Press **A** on the block. **MOVE** lets you carry it with the D-pad: **A** drops it and **B** cancels. **ERASE** removes it, and **L2** brings it back.

## Mixing and effects

**MENU** has three sound pages, and **L1/R1** switch between them:

- **MIX:** how loud each sound is, where it sits between left and right, and how much echo and reverb it gets.
- **SOUND:** the character of each sound.
- **FX:** the echo (DELAY) and reverb themselves.

![The MIX page](guide/mix.png)

| Button | What it does |
|---|---|
| **L1 / R1** | change page |
| **L2 / R2** | choose a sound, or a setting on FX |
| **Up / Down** | choose a row |
| **Left / Right** | change the value |
| **A** | mute the sound |
| **X** | solo: hear only that sound |

Things to try on FX:

- **Freeze the reverb:** turn its DECAY all the way up and whatever is ringing hangs in the air.
- **TAPE echo:** set MODE to TAPE, then change TIME while it plays. The pitch bends like old tape.
- **Endless echo:** turn FEEDBACK above about 85. It keeps going until you turn it down.

The main menu also has the speed (TEMPO), note length (GATE), and key (ROOT and SCALE).

## Saving

Spore saves your current patch by itself and brings it back next time.

To keep several, open **MENU → PATCHES**. There are eight slots, each showing a small map of its patch. **A** loads, **X** saves and **Y** erases. If that would lose something, Spore asks you to press again.

Changes you make after saving don't go into the slot until you save again.

## The blocks

They're grouped by what they're for. The list in Spore shows a short description of each one.

| Row | What it's for | Start with |
|---|---|---|
| **MAKE** | start pulses and give them numbers | SOURCE, DRUNK |
| **ROUTE** | send pulses somewhere else | TURN, FORK |
| **SHAPE** | do sums on the numbers | ADD |
| **TIME** | hold pulses back or let only some through | CHANCE |
| **SOUND** | play notes and move the mixer | NOTE, CHORD |

A full page for each block is on its way. Until then, the [glossary](../GLOSSARY.md) explains them all in more technical terms.

## If something seems wrong

- **No sound?** Check that you've pressed play, that the volume is up, and that the sound isn't muted on the MIX page.
- **A block does nothing when a pulse arrives?** Most blocks only work on pulses that come from behind. Press **X** to turn the block. Pulses also disappear at the edge of the map.
- **Too much going on?** **MENU → PANIC** silences everything and clears the pulses. Your blocks stay.
- **Made a mistake?** **L2** undoes it, but only the last change.
