# GanbaRide arcade version, native on PC and Android

An unofficial fan project: the arcade mode of the Nintendo DS game *Kamen Rider Battle: GanbaRide – Card Battle Taisen* running natively on Windows and Android instead of in an emulator. The game's machine code is converted to C once, and new code takes the place of the DS hardware.

**This repository holds source code only.** There is no game file, no converted game code, no picture, sound or story text from the game, and no finished program. You need a game file made from your own cartridge. Please don't ask for one here.

## What it does

- Straight into the arcade, with all 705 cards and every arcade version (第1彈 to 第9彈) unlocked
- Battles against the computer, or straight to an EX boss
- Online battles: one player opens a room and gets a 6-digit PIN, the other one types it in. PC and phone can play each other
- Card book: mark up to 32 hero cards and 8 special cards as favourites
- Cards sorted by 超人技能 (front, rear, both places, special)
- 3D drawn at 4 times the size, movement at 60 pictures a second, smoother sound
- Speed key (2x, 4x), keyboard and controller settings, half-transparent buttons on the phone
- Menus, rider names and labels in Traditional Chinese with Hong Kong names (幪面超人)

The same source also builds the normal version of the DS game.

## Build it (Windows, 64 bit)

You need [Python 3.12](https://www.python.org/) or later with `python -m pip install pillow numpy`, and two tools unpacked into these folders:

| Tool | Folder |
|---|---|
| [w64devkit](https://github.com/skeeto/w64devkit/releases) (tested with 2.12.1) | `pc-port/tools/w64devkit` |
| [SDL 3.4.22](https://github.com/libsdl-org/SDL/releases), the `mingw` development package | `pc-port/tools/SDL3-3.4.22` |

Put your game file into the main folder as `game.nds`. It is only read, never changed. Tested with the Japanese version, code `B8RJ`, SHA-1 `0b391cbde9b7794ad116ed2fc4839c27f0a8d145`. Then, in the main folder:

```
python rom-analysis/ndsfs.py game.nds rom-analysis/extracted
python rom-analysis/paz.py rom-analysis/extracted/files rom-analysis/extracted/paz
python pc-port/recomp.py
python -X utf8 zh-hant/build_pc.py game.nds
python pc-port/build.py
```

Start `arcade-pc/arcade.exe` for the arcade version, or `pc-port/ganbaride.exe` for the normal game. Without the fourth step the game stays in Japanese, and the page of the card book sorted by skill is missing.

`python -X utf8 zh-hant/cards_hd.py` makes sharper card pictures (optional, needs [Real-ESRGAN ncnn Vulkan](https://github.com/xinntao/Real-ESRGAN/releases) in `pc-port/tools/realesrgan/app`). Run the last step again afterwards.

### Android

With Android Studio's SDK, NDK and build tools installed, after the steps above:

```
python android-port/build.py arcade
```

This makes `android-port/GanbaRide-Arcade.apk` (arm64, Android 8 or later). The app asks for the game file once. The first build also makes your own signing key; keep `signing.keystore` and `signing.pass`, or phones will not take updates.

**Don't pass on what you build.** The programs, `.dat` files and the APK contain code and pictures from the game.

## Playing online

Both players need the same version. The lobby finds a friend on the same Wi-Fi directly. Over the internet it uses public MQTT servers (HiveMQ, EMQX, Mosquitto) and STUN servers (Google, Cloudflare) to exchange addresses, and connects both players directly when the routers allow it. The addresses are scrambled with the PIN, but six digits are not a real secret: treat the lobby as a game among friends, not as private communication. If a friend cannot connect, forwarding UDP port 47810 to the PC that opened the room should help.

## How it is put together

| Folder | What is in it |
|---|---|
| `rom-analysis/` | reads the game file, unpacks its archives and pictures |
| `pc-port/recomp.py` | converts the ARM9 and ARM7 machine code to C |
| `pc-port/src/` | what the DS hardware did (graphics, sound, input, saving), the window, the arcade version (`arcade.c`) and the online battles (`net.c`) |
| `android-port/` | the Android app, sharing `pc-port/src` |
| `zh-hant/` | Traditional Chinese: menu words, names, labels and short captions, and the tools that draw them into the game's pictures |

The game's own cartridge check is left as it is and runs unchanged. The translations of the story and of the card descriptions are not in this repository, because they are built on the game's own texts; those parts stay Japanese in what you build from here.

## Not tested yet

A real phone, a real controller, and two players on two different home networks. It has been tried on one PC and on a simulated phone.

## Credits and rights

Kamen Rider, GanbaRide and the game belong to Ishimori Production, Toei, Bandai and Bandai Namco. This project has no connection with them or with Nintendo.

The font is [Cubic 11](https://github.com/ACh-K/Cubic-11) (SIL Open Font License, see `zh-hant/font/OFL.txt`). The picture enlarging in `scale.c` follows the ideas of Hyllian's Super-xBR.

## 繁體中文簡介

這是非官方的愛好者作品，令 DS 遊戲的街機模式可以直接在 Windows 和 Android 上執行，並可用 6 位數字 PIN 和朋友連線對戰。**這裡只有我們自己寫的程式碼，沒有遊戲檔、遊戲圖片、劇情文字或已完成的程式。** 你需要用自己的卡帶製作遊戲檔，再按上面的步驟自行建立。請不要在這裡索取遊戲檔，也不要分發建立出來的程式。
