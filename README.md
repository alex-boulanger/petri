# Petri

**Grow music on a grid, on a pocket console.**

Petri is a music toy for the [TrimUI Brick](https://www.trimui.com/). You place blocks on a grid. Little pulses travel between them, and when a pulse reaches a note, you hear it. Add a few more blocks and the patch starts to play itself: drifting melodies, slow drones, rhythms that only line up now and then.

You don't need to read music. Notes always follow the scale you choose.

| Light | Dark |
| --- | --- |
| ![A Petri patch with pulses moving between blocks, light theme](docs/light-mode.png) | ![The same patch in the dark theme](docs/dark-mode.png) |

**New here? [Make your first patch](docs/GUIDE.md)** in about five minutes.

## What's in it

- **Four tracks and five sound engines:** electric, plucked, struck, chords and noise, with a mixer.
- **22 kinds of block** that make, steer, change and time the pulses.
- **Echo and a long reverb** you can freeze, and that pulses can control.
- **Eight save slots**, plus automatic saving.
- **Light and dark themes.**

It works on its own: no computer, phone or internet needed.

## What you need

- A TrimUI Brick running [NextUI](https://github.com/LoveRetro/NextUI). That is the only console Petri has been tested on.
- Headphones, if you want to enjoy the stereo echo and reverb.

## Install

Petri is a **beta**: it works, but expect changes, and back up patches you care about.

1. Download the latest `Petri-X.Y.Z.zip` from the [releases page](https://github.com/alex-boulanger/petri/releases) and unzip it. You get a `Petri.pak` folder.
2. Copy that folder into `Tools/tg5040` on the Brick's SD card.
3. On the Brick, open **Tools → Petri**.

**To update,** copy the files from the new `Petri.pak` into the one on the SD card. Don't replace the whole folder: your patches are saved inside it.

To build it yourself, see [Developing Petri](docs/DEVELOPING.md).

## More

- **[Guide](docs/GUIDE.md):** first patch, buttons, mixing and saving
- **[Changelog](CHANGELOG.md):** what's new
- **[Developing Petri](docs/DEVELOPING.md):** building it, running it on a Mac, MIDI, and how it works inside

## Licence

MIT: you can use, change and share Petri freely. See [LICENSE](LICENSE).
