# Spore

**Grow music on a grid, on a pocket console.**

Spore is a music toy for the [TrimUI Brick](https://www.trimui.com/). You place blocks on a grid. Little pulses travel between them, and when a pulse reaches a note, you hear it. Add a few more blocks and the patch starts to play itself: drifting melodies, slow drones, rhythms that only line up now and then.

You don't need to read music. Notes always follow the scale you choose.

| Light | Dark |
| --- | --- |
| ![A Spore patch with pulses moving between blocks, light theme](docs/light-mode.png) | ![The same patch in the dark theme](docs/dark-mode.png) |

**New here? [Make your first patch](docs/GUIDE.md)** in about five minutes.

## What's in it

- **Four tracks and five sound engines:** electric, plucked, struck, chords and noise, with a mixer.
- **22 kinds of block** that make, steer, change and time the pulses.
- **Echo and a long reverb** you can freeze, and that pulses can control.
- **Eight save slots**, plus automatic saving.
- **Light and dark themes.**

It works on its own: no computer, phone or internet needed.

## What you need

- A TrimUI Brick running [NextUI](https://github.com/LoveRetro/NextUI). That is the only console Spore has been tested on.
- Headphones, if you want to enjoy the stereo echo and reverb.

## Install

Spore is in early development, and **there is no ready-made download yet**. For now you have to build it yourself, which takes some programming tools: see [Developing Spore](docs/DEVELOPING.md).

Once built, copy the `Spore.pak` folder into `Tools/tg5040` on the SD card, then open **Tools → Spore** on the Brick.

## More

- **[Guide](docs/GUIDE.md):** first patch, buttons, mixing and saving
- **[Changelog](CHANGELOG.md):** what's new
- **[Developing Spore](docs/DEVELOPING.md):** building it, running it on a Mac, MIDI, and how it works inside
