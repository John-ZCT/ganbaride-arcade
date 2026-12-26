# GanbaRide：在電腦和 Android 手機直接執行

[English](README.md)

這是非官方的愛好者作品，令 Nintendo DS 遊戲《Kamen Rider Battle: GanbaRide – Card Battle Taisen》（仮面ライダーバトル ガンバライド カードバトル大戦）不用模擬器，直接在 Windows 和 Android 上執行，並可選擇繁體中文或日文。作品分為兩個版本：完整的 DS 遊戲，以及全部解鎖、可以連線對戰的街機版。我們用新寫的程式取代 DS 的硬件，直接執行你自己遊戲檔案裡的程式碼。

**這裡沒有任何遊戲內容。** 無論是程式碼頁面還是下載檔，都沒有遊戲檔案、遊戲程式碼、圖片、聲音或劇情文字。你需要用自己的卡帶製作遊戲檔案，請不要在這裡索取。

## 下載

請到[最新版本](https://github.com/John-ZCT/ganbaride-arcade/releases/latest)下載，每個版本只有一個檔案：

| | Windows 10 或 11（64 位元） | Android 8 或以上（arm64） |
|---|---|---|
| 完整 DS 遊戲 | `GanbaRide.exe` | `GanbaRide.apk` |
| 街機版 | `GanbaRide-Arcade.exe` | `GanbaRide-Arcade.apk` |

1. 將程式放進一個獨立的資料夾，然後開啟。手機請開啟 APK，並允許安裝。
2. 第一次開啟時，選擇你的遊戲檔案（`.nds`，日版，編號 `B8RJ`）。程式只會複製檔案，不會改動原檔。
3. 開始遊戲。語言、按鍵、畫面和聲音都可以在設定更改；手機的語言選項在開始畫面和遊戲中的選單（≡）。

程式沒有數碼簽署，Windows 可能會提示發行者不明。遊戲進度儲存在程式旁邊的 `GanbaRide-data` 或 `GanbaRide-Arcade-data` 資料夾，搬移或更新程式時請保留這個資料夾。

下載版的選單、名稱、技能和標示都是繁體中文。**劇情和卡片說明仍然是日文**，因為這些譯文是根據遊戲原文寫成的，所以不會在這裡公開。

## 功能

街機版：

- 一開始就進入街機，全部 705 張卡片和第 1 彈至第 9 彈都已解鎖
- 和電腦對戰，或者直接挑戰 EX BOSS
- 連線對戰：一人開設房間，得到 6 位數字 PIN，朋友輸入後就可以加入。電腦和手機可以互相對戰
- 卡片簿：可以登記最多 32 張超人卡和 8 張特別卡為我的最愛
- 按超人技能分類卡片（前衛、後衛、全部、特殊）

兩個版本都有：

- 繁體中文（香港譯名，例如幪面超人）或日文，可在設定轉換
- 3D 畫面以 4 倍大小繪製，動作每秒 60 格，聲音更順滑
- 加速鍵（2 倍、4 倍）、鍵盤和手掣設定，手機有半透明的螢幕按鍵

## 連線對戰

雙方要使用相同的版本，但語言可以不同。在同一個 Wi-Fi 之下，程式會直接找到朋友。經互聯網連線時，程式會用公開的 MQTT 伺服器（HiveMQ、EMQX、Mosquitto）和 STUN 伺服器（Google、Cloudflare）交換地址，只要路由器允許，雙方就會直接連線。地址會用 PIN 打亂，但 6 位數字並不是真正的密碼，請當作朋友之間的遊戲，不要視為私密通訊。如果朋友連不到，可以在路由器將 UDP 47810 埠轉送到開設房間的電腦。

## 自行建立（Windows，64 位元）

需要 [Python 3.12](https://www.python.org/) 或以上，並執行 `python -m pip install pillow numpy`，另外將兩個工具解壓到以下資料夾：

| 工具 | 資料夾 |
|---|---|
| [w64devkit](https://github.com/skeeto/w64devkit/releases)（以 2.12.1 測試） | `pc-port/tools/w64devkit` |
| [SDL 3.4.22](https://github.com/libsdl-org/SDL/releases) 的 `mingw` 開發套件 | `pc-port/tools/SDL3-3.4.22` |

將遊戲檔案放到主資料夾，命名為 `game.nds`。程式只會讀取它，不會改動。測試時使用日版 `B8RJ`，SHA-1 為 `0b391cbde9b7794ad116ed2fc4839c27f0a8d145`。然後在主資料夾執行：

```
python rom-analysis/ndsfs.py game.nds rom-analysis/extracted
python rom-analysis/paz.py rom-analysis/extracted/files rom-analysis/extracted/paz
python -X utf8 zh-hant/build_pc.py game.nds menus
python pc-port/build.py release
```

完成後會有 `release/GanbaRide.exe` 和 `release/GanbaRide-Arcade.exe`。

安裝 Android Studio 的 SDK、NDK 和 build tools 之後，可以再建立兩個 APK：

```
python android-port/build.py release
python android-port/build.py release arcade
```

第一次建立時會產生你自己的簽署金鑰。請保留 `signing.keystore` 和 `signing.pass`，否則手機不會接受之後的更新。

各資料夾的用途和其他細節，請看[英文說明](README.md#how-it-is-put-together)。

## 尚未測試

真正的手機、真正的手掣，以及兩個不同家居網絡之間的對戰。目前只在一部電腦和模擬手機上試過。

## 鳴謝和權利

幪面超人、GanbaRide 和遊戲屬於石森製作公司、東映、Bandai 和 Bandai Namco。本作品和這些公司以及任天堂都沒有關係。

字型是 [Cubic 11](https://github.com/ACh-K/Cubic-11)（SIL Open Font License，見 `zh-hant/font/OFL.txt`）。`scale.c` 的圖片放大方法參考了 Hyllian 的 Super-xBR。Windows 程式內含 [SDL 3](https://github.com/libsdl-org/SDL)（zlib 授權）。
