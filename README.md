# GanbaRide, native on PC and Android

[繁體中文說明](README.zh-Hant.md)

An unofficial fan project: the Nintendo DS game *Kamen Rider Battle: GanbaRide – Card Battle Taisen* running natively on Windows and Android instead of in an emulator, in Traditional Chinese or Japanese. It comes in two versions: the whole DS game, and an arcade version with everything unlocked and online battles. New code takes the place of the DS hardware and runs the game's code straight from your own game file.

**There is nothing of the game in here.** No game file, no game code, no picture, sound or story text, neither in this repository nor in the downloads. You need a game file made from your own cartridge. Please don't ask for one here.

## Download

From the [latest release](https://github.com/John-ZCT/ganbaride-arcade/releases/latest). Each version is one file:

| | Windows 10 or 11 (64 bit) | Android 8 or later (arm64) |
|---|---|---|
| The DS game | `GanbaRide.exe` | `GanbaRide.apk` |
| Arcade version | `GanbaRide-Arcade.exe` | `GanbaRide-Arcade.apk` |

1. Put the program into a folder of its own and start it. On the phone, open the APK and allow the installation.
2. Choose your game file (`.nds`, Japanese version, code `B8RJ`) once. It is copied and never changed.
3. Play. The language, keys, picture and sound are in the settings; on the phone, the language is on the start screen and in the menu (≡).

Windows may warn about an unknown publisher, because the programs are not signed. Your saved game is in the folder `GanbaRide-data` or `GanbaRide-Arcade-data` beside the program: keep that folder when you move or update it.

In the downloads, menus, names, skills, labels and card descriptions are in Traditional Chinese. **The story stays Japanese**; its translation is not given out here.

## What it does

Arcade version:

- Straight into the arcade, with all 705 cards and every arcade version (第1彈 to 第9彈) unlocked
- Battles against the computer, or straight to an EX boss
- Online battles: one player opens a room and gets a 6-digit PIN, the other one types it in. PC and phone can play each other
- Card book: mark up to 32 hero cards and 8 special cards as favourites
- Cards sorted by 超人技能 (front, rear, both places, special)

Both versions:

- Traditional Chinese with Hong Kong names (幪面超人), or Japanese, switched in the settings
- 3D drawn at 4 times the size, movement at 60 pictures a second, smoother sound
- Speed key (2x, 4x), keyboard and controller settings, half-transparent buttons on the phone

## Build it yourself (Windows, 64 bit)

You need [Python 3.12](https://www.python.org/) or later with `python -m pip install pillow numpy`, and two tools unpacked into these folders:

| Tool | Folder |
|---|---|
| [w64devkit](https://github.com/skeeto/w64devkit/releases) (tested with 2.12.1) | `pc-port/tools/w64devkit` |
| [SDL 3.4.22](https://github.com/libsdl-org/SDL/releases), the `mingw` development package | `pc-port/tools/SDL3-3.4.22` |

Put your game file into the main folder as `game.nds`. It is only read, never changed. Tested with the Japanese version, code `B8RJ`, SHA-1 `0b391cbde9b7794ad116ed2fc4839c27f0a8d145`. Then, in the main folder:

```
python rom-analysis/ndsfs.py game.nds rom-analysis/extracted
python rom-analysis/paz.py rom-analysis/extracted/files rom-analysis/extracted/paz
python -X utf8 zh-hant/build_pc.py game.nds menus
python pc-port/build.py release
```

This makes `release/GanbaRide.exe` and `release/GanbaRide-Arcade.exe`. Without the word `release`, the last step makes `pc-port/ganbaride.exe` and `arcade-pc/arcade.exe` with their files beside them, for trying changes.

`python -X utf8 zh-hant/cards_hd.py` makes sharper card pictures for the version without `release` (optional, needs [Real-ESRGAN ncnn Vulkan](https://github.com/xinntao/Real-ESRGAN/releases) in `pc-port/tools/realesrgan/app`). They are the game's own pictures, enlarged, so don't pass them on.

### Android

With Android Studio's SDK, NDK and build tools installed, after the steps above:

```
python android-port/build.py release
python android-port/build.py release arcade
```

This makes the two APKs in `release/` (arm64, Android 8 or later). The first build also makes your own signing key; keep `signing.keystore` and `signing.pass`, or phones will not take updates.

## Playing online

Both players need the same version; the languages may differ. The lobby finds a friend on the same Wi-Fi directly. Over the internet it uses public MQTT servers (HiveMQ, EMQX, Mosquitto) and STUN servers (Google, Cloudflare) to exchange addresses, and connects both players directly when the routers allow it. The addresses are scrambled with the PIN, but six digits are not a real secret: treat the lobby as a game among friends, not as private communication. If a friend cannot connect, forwarding UDP port 47810 to the PC that opened the room should help.

## How it is put together

| Folder | What is in it |
|---|---|
| `rom-analysis/` | reads the game file, unpacks its archives and pictures |
| `pc-port/src/` | runs the game's ARM9 and ARM7 code from the game file (`walk.c`), does what the DS hardware did (graphics, sound, input, saving), the window, the arcade version (`arcade.c`) and the online battles (`net.c`) |
| `pc-port/recomp.py` | the older way, converting the machine code to C. Now only for the test program, which checks `walk.c` against it |
| `android-port/` | the Android app, sharing `pc-port/src` |
| `zh-hant/` | Traditional Chinese: menu words, names, labels and short captions, and the tools that draw them into the game's pictures. The result holds only what is different from the game file |

The game's own cartridge check is left as it is and runs unchanged. The translations of the story and of the card descriptions are not in this repository, because they are built on the game's own texts: in a version you build yourself, those parts stay Japanese. The downloads have the Chinese card descriptions.

## Not tested yet

A real phone, a real controller, and two players on two different home networks. It has been tried on one PC and on a simulated phone.

## Credits and rights

Kamen Rider, GanbaRide and the game belong to Ishimori Production, Toei, Bandai and Bandai Namco. This project has no connection with them or with Nintendo.

The font is [Cubic 11](https://github.com/ACh-K/Cubic-11) (SIL Open Font License, see `zh-hant/font/OFL.txt`). The picture enlarging in `scale.c` follows the ideas of Hyllian's Super-xBR. The Windows programs contain [SDL 3](https://github.com/libsdl-org/SDL) (zlib licence).
