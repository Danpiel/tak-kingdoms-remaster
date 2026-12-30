# TAK Remaster: Total Annihilation: Kingdoms

*[По-русски](README.ru.md)* · **[Download](../../releases/latest)** · **[Guide](docs/GUIDE.md)**: installing, all settings, problems

## Quick start

1. Install [Total Annihilation: Kingdoms from GOG](https://www.gog.com/game/total_annihilation_kingdoms).
2. **[Download Setup.exe](../../releases/latest/download/Setup.exe)**, start it and press **Install**. It fetches the textures itself (5.8 GB).
3. Play with the shortcut **TAK Remaster** on the desktop.

Windows shows a warning? The file is not signed: press **More info**, then **Run anyway**. You need 11 GB of free space. [More about installing](#install)

## About the remaster

An unofficial remaster of **Total Annihilation: Kingdoms** (Cavedog Entertainment, 1999) with The Iron Plague: resolutions up to 4K, textures in four times the detail, interface scaling and smooth motion.
It changes no rules, units or missions. It is made for the **GOG version 2.1.0.23** and needs your own copy of the game.

![The battlefield in high resolution](docs/images/game.jpg)

*Taken at 2560×1440 with the interface at ×2*

## Before and after

Left the graphics of the original game, right the remaster. The same place in the same battle at 2560×1440, pixel for pixel.

![Buildings: original graphics and remaster](docs/images/compare-buildings.png)

![Units, ground and magic: original graphics and remaster](docs/images/compare-effects.png)

![Trees: original graphics and remaster](docs/images/compare-palms.png)

![Main menu: original graphics and remaster](docs/images/compare-menu.png)

![Fonts and interface: original graphics and remaster](docs/images/compare-text.png)

## What it does

* Any resolution, 3840×2160 included. On a smaller monitor the picture is scaled down to the screen
* Textures in four times the detail: ground, trees, rocks, interface, fonts, icons, fire, explosions and spells, and the pictures on units and buildings
* Units and buildings are drawn from their models in 2, 4 or 8 times the detail instead of being stretched
* A redrawn main menu, its moving figures included
* Separate scales for the interface and the battlefield
* Units move smoothly between the steps of the game. Turning, speed and the battle itself stay as they were
* Soft edges of the unexplored map and the fog of war, an even ring under selected units
* Output through Direct3D 11 or Vulkan
* A launcher in the style of the game: the remaster, the original graphics with all fixes, or the original game. In English and Russian

![The launcher](docs/images/launcher.jpg)

## Install

1. Install [Total Annihilation: Kingdoms from GOG](https://www.gog.com/game/total_annihilation_kingdoms).
2. Download `Setup.exe` (11 MB) from the [latest release](../../releases/latest) and start it. Windows may warn about it, because the file is not signed.
3. Check the folder of the game and press **Install**. The game can be played as soon as the remaster itself is in place, but it is better to wait for the textures.
4. Wait for the textures: they are ready made, the installer downloads them (5.8 GB). That can be interrupted and continued later.
5. Start the game with the shortcut **TAK Remaster**.

The remaster with its textures takes about 11 GB on the disk of the game.

The files of the game are not changed, the remaster is put next to them. To remove it, start the installer again and press **Remove**. Your saved games stay.

More in the [guide](docs/GUIDE.md).

## You need the game

The game itself is not in here. The textures were made from its pictures with the network [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN), and the rights to them stay with the owners of the game.
They are packed with a key that is made of `data.hpi` and `terrain.hpi`: without an installed copy of the game they cannot be opened. Don't share the unpacked ones.

## Build

Needs Windows, Git Bash and 64-bit Python 3.12. The C++ compiler is Zig from the Python packages, the C# compiler comes with Windows.

```
python -m venv venv
venv/Scripts/pip install -r requirements.txt
PYTHON=venv/Scripts/python ./build.sh
venv/Scripts/python installer/build.py dxvk textures dist
```

`dxvk` is a folder with `d3d11.dll` and `dxgi.dll` from `x32` of a [DXVK release](https://github.com/doitsujin/dxvk/releases) and its `LICENSE`. `textures` is the `Setup.exe` of the [latest release](../../releases/latest), which knows what is where in the packed textures, or a folder made by `installer/textures.py`. The result is `dist/Setup.exe`. It downloads the textures from the release of its own version, so the files `TAK-Remaster-textures-*.bin` belong there too.
`installer/test.py dist/Setup.exe` checks installing, updating and removing with stand-ins for the files of the game, `installer/test_textures.py dxvk` checks the download.

The textures can be made anew from an installed game. That takes about 25 minutes on a Radeon RX 9060 XT:

```
venv/Scripts/python builder/build_all.py --game <folder of the game> --work <empty folder on the same disk>
venv/Scripts/python installer/textures.py <folder of the game>/takremaster <folder of the game> textures
```

| Folder | |
| --- | --- |
| `src/` | `glide3x.dll`, the renderer the game loads instead of the Glide driver, and the launcher |
| `builder/` | the tools that make the textures out of the game, started by `build_all.py` |
| `installer/` | `Setup.exe` and the script that packs it |

## Thanks

[Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) and [ncnn](https://github.com/Tencent/ncnn) enlarge the pictures, [DXVK](https://github.com/doitsujin/dxvk) brings Vulkan, [Zig](https://ziglang.org) builds the programs.
Everything in the installer is listed in [THIRD-PARTY.md](THIRD-PARTY.md). The code of this project is under the [MIT licence](LICENSE).

Total Annihilation: Kingdoms belongs to its owners. This project is not connected with them.
