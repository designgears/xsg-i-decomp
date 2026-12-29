# Xenosaga Episode I Redux

[Website](https://designgears.github.io/xenosaga-redux/) · [Download](https://github.com/designgears/xenosaga-redux/releases/latest) · [Report a problem](https://github.com/designgears/xenosaga-redux/issues)

![Shion fires her cannon at a large robot, in the new graphics engine](docs/media/hero-1.webp)

**Xenosaga Episode I: Der Wille zur Macht**, the PlayStation 2 game, as a native PC game for Linux, Windows and macOS.
It is not an emulator. The game's code was decompiled to C, is built for your computer, and is drawn by a new renderer
with Vulkan.

**You need your own copy of the game.** Nothing here contains game data: the game reads everything from an image of your
disc, the North American release (SLUS-20469).

> This project is developed with AI assistance.

## Playing it

1. Download the package for your system from the [latest release](https://github.com/designgears/xenosaga-redux/releases/latest).

   | System | File | What to do | Needs |
   | --- | --- | --- | --- |
   | Linux | `Xenosaga_Episode_I_Redux-x86_64.AppImage` | make it executable and run it | 64-bit, Vulkan 1.1 |
   | Windows | `Xenosaga_Episode_I_Redux-windows.zip` | unzip it and run `xsg.exe` | Windows 10 or 11, 64-bit, Vulkan 1.1 |
   | macOS | `Xenosaga_Episode_I_Redux-macos.dmg` | drag the app to Applications | Apple silicon, macOS 14.4 or later |

   The Mac app is not signed by an Apple developer, so its first start needs System Settings > Privacy & Security >
   Open Anyway. There is no version for Intel Macs.
2. Put your disc image next to the game: `.iso`, `.chd`, `.cso`, `.zso`, `.bin`/`.cue`, or a folder with the disc's files.
   It starts by itself; otherwise a setup screen asks for the image once.
3. Play with a gamepad, the keyboard or the mouse. F1 or Esc opens the settings, saves and mods, and every key can be changed.

If the game stops, it says why and writes a crash report. Please send that file with a few words on what you did.

## What is new

The story, the rules and the numbers are the disc's own, and the original picture and menus are still there in the settings.

| PlayStation 2 picture | New graphics engine |
| --- | --- |
| <img src="docs/media/crop-city-ps2.webp" width="420" alt="Shion in the city as the PlayStation 2 drew it, a 100% crop"> | <img src="docs/media/crop-city-new.webp" width="420" alt="The same crop in the new graphics engine"> |
| <img src="docs/media/crop-shuttle-ps2.webp" width="420" alt="Shion in a shuttle's doorway as the PlayStation 2 drew it, a 100% crop"> | <img src="docs/media/crop-shuttle-new.webp" width="420" alt="The same crop in the new graphics engine"> |

100% crops of a 2560 × 1920 picture, the new one at the Redux preset.

- **Picture:** wide screens up to 24:9, frame rates up to your display's, higher resolutions, sharper textures and skies,
  and a photo mode. The new graphics engine (a preview) adds shadows that fall the way each place is lit,
  light from spells and explosions, reflections, relief and softer edges; "Original" draws the game as the PlayStation 2 did.
- **Camera:** an optional third-person camera that follows the party, turned with the mouse or the right stick.
- **Menus:** new menus for the camp menu, shops, save points and minigames. The original ones are one setting away.
- **Map and log:** a minimap, a large map of each area (M), what is still to be found, and a log of the current goal (J).
- **Saves:** save almost anywhere, autosave, quicksave (F5) and quickload (F9). Saves from a PlayStation 2 memory card or
  from PCSX2 can be imported, and those of an earlier release are taken over.
- **Fights:** auto battle (L3), quick heal (H), faster animations, five difficulty levels, and Try again after a loss.
- **Extras:** a Theater for the scenes and the music, an enemy book, a randomizer and New Game+.
- **Text and languages:** larger, faster or instant text, auto-advance, and menus in English, German, French, Italian,
  Spanish and Brazilian Portuguese. The dialogue stays the disc's English unless a mod translates it.
- **Mods:** replaced files, text, textures, 3D models (`.glb`), sound and movies, switched on and off in the game. A
  model can say what is hair, skin, cloth or an eye, and is lit as that.
- **Accessibility:** less screen shake, dimmer flashes, color-blind-safe marks, a larger pointer, subtitle backgrounds,
  and menus, messages and fights read aloud.

| | |
| --- | --- |
| ![A fight with its new display](docs/media/fight.webp) | ![The Theater](docs/media/theater.webp) |
| ![The map of an area](docs/media/map.webp) | ![The Progress page](docs/media/progress.webp) |

RetroAchievements work in casual mode (off by default; Settings, Achievements). All 73 of the set unlock in tests against a
stand-in for the server.

Not tried yet: HDR on an HDR screen, and the Steam Deck itself.

## Guides

- [Disc images and the Steam Deck](port/docs/SETUP.md)
- [Every setting and key](port/docs/MENU.md)
- [Making mods](port/docs/MODS.md) and [texture packs](port/docs/MODS_TEXTURES.md)
- [Translating the menus](port/docs/TRANSLATING.md)
- [What is left to do](port/docs/TODO.md)

## Building the game

No game files are needed to build. On Linux:

```sh
# Arch, with the multilib repository switched on
sudo pacman -S --needed base-devel git cmake ninja python lib32-glibc lib32-gcc-libs sdl3 shaderc vulkan-headers curl clang lld llvm

git clone https://github.com/designgears/xenosaga-redux
cd xenosaga-redux
cmake -S port -B port/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build port/build
port/build/xsg
```

The Windows and Mac versions are built from Linux too, apart from the Mac's renderer and app, which need a Mac.
[release.yml](.github/workflows/release.yml) has every step of all three packages; [WINDOWS.md](port/docs/WINDOWS.md),
[MACOS.md](port/docs/MACOS.md) and [PACKAGING.md](port/docs/PACKAGING.md) explain them.

`port/tests/check.sh` runs the quick checks, which need no disc either.

## Where things are

| Folder | What it holds |
| --- | --- |
| `src/`, `include/` | the game's own code, decompiled to C |
| `port/runtime/` | what stands in for the PlayStation 2: files, sound, input, saves, mods |
| `port/gpu/` | the renderer and the new menus |
| `port/x32/` | turns the game, written for 32 bits, into a 64-bit program |
| `port/docs/` | how all of it works |
| `docs/` | the website |

[DECOMP.md](DECOMP.md) is about the decompilation the port is built on.

## Contributing

Bug reports, translations and fixes are welcome. Before a pull request, run `port/tests/check.sh`. Never add anything from the
disc: no files, no text archives, no pictures or sound.

## License

[GNU General Public License, version 3](LICENSE). [NOTICE.md](NOTICE.md) says who began the decompilation and what the
license does not cover: the game itself and third-party code.

## Disclaimer

A legally obtained copy of the game is required. No original game binaries or
copyrighted game assets are distributed in this repository. The website in `docs/` shows screenshots
and short clips of the port running. All game rights belong
to their respective owners; this project is not affiliated with or endorsed by them.
