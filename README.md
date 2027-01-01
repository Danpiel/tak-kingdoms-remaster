# TAK Remaster: Total Annihilation: Kingdoms

*[По-русски](README.ru.md)* · **[Download](../../releases/latest)** · **[Guide](docs/GUIDE.md)**: installing, all settings, problems

## Quick start

1. Install [Total Annihilation: Kingdoms from GOG](https://www.gog.com/game/total_annihilation_kingdoms).
2. **[Download Setup.exe](../../releases/latest/download/Setup.exe)**, start it and press **Install**. It fetches the textures itself (5.8 GB).
3. Play with the shortcut **TAK Remaster** on the desktop.

Windows shows a warning? The file is not signed: press **More info**, then **Run anyway** ([is it safe?](#is-it-safe)). You need 11 GB of free space. [More about installing](#install)

## Is it safe?

You can check it yourself:

* **GitHub builds `Setup.exe`**, not somebody's computer: from the code in this repository, [in public](../../actions/workflows/build.yml). Every release since 1.5.2 has a [signed build record](../../attestations). To compare your download with it: `gh attestation verify Setup.exe --repo Danpiel/tak-kingdoms-remaster`
* **Updates are signed:** the remaster only updates itself to a version whose checksums are signed with the key of its author. That key lies on a hardware token, so nobody can slip in other files, not even with access to the page of the project
* **Building it yourself gives the same programs:** `build.sh` makes `TAK Remaster.exe` and `glide3x.dll` byte for byte as they are in `Setup.exe`
* **The textures it downloads are only data.** Each piece is compared with a [list in this repository](installer/set/set.txt)
* **An antivirus program may still object:** the programs are new and not signed by a company, which some of them distrust, Microsoft Defender among them. The build record tells you whether your file is the one GitHub has built from this code. [How to get a file out of quarantine](docs/GUIDE.md#a-file-is-in-quarantine)
* **VirusTotal** has about 70 antivirus programs look at every release. Here is what they say:

<!-- virustotal: written by .github/virustotal.py -->
| File | Antivirus programs that object | |
| --- | --- | --- |
| `Setup.exe` | **9** of 68 (APEX, Bkav, CrowdStrike, Cylance, Malwarebytes, Microsoft, Symantec, Trapmine, VBA32) | [report](https://www.virustotal.com/gui/file/4676dd4c8269e6c33fe3eb1a5f021183ed8992b6186ea1cfc6cef1a741ba19dd) |
| `Setup.exe` → `TAK Remaster.exe` | **1** of 70 (Trapmine) | [report](https://www.virustotal.com/gui/file/0c1b5584a9a8777be20ffc9c92e57f7035aced0bab318da59e98325be5009e06) |
| `Setup.exe` → `glide3x.dll` | **19** of 70 (ALYac, Antiy-AVL, Arcabit, BitDefender, CTX, Cylance, DeepInstinct, Emsisoft, GData, Google, Lionic, McAfeeD, MicroWorld-eScan, Microsoft, Symantec, TrendMicro-HouseCall, VIPRE, Varist, ViRobot) | [report](https://www.virustotal.com/gui/file/3e2ba2b59ce10d2fca593a26600b7f456c74c777cd507f5a74bc7b6f4ea1d215) |
| `Setup.exe` → `Uninstall.exe` | **9** of 69 (APEX, Bkav, Elastic, Malwarebytes, McAfeeD, Microsoft, Symantec, Tamiza, Trapmine) | [report](https://www.virustotal.com/gui/file/2c255aca7640b346685932065872035fc29abf363dacf899113b925b68079d58) |
| `Setup.exe` → `d3d11.dll` | **1** of 70 (VBA32) | [report](https://www.virustotal.com/gui/file/4a0d231282b66d2a2f3aabf0c1080439e7bbafd38f008d855e6342ba16e096df) |
| `Setup.exe` → `dxgi.dll` | **1** of 70 (VBA32) | [report](https://www.virustotal.com/gui/file/2fa0fd986c7dc7991a1a615d91cbe3136af6a32f238ffcd53bb81aea08f5d8f8) |

*Files of [version 1.5.3](../../releases/tag/v1.5.3), checked on 2027-01-01 ([log](https://github.com/Danpiel/tak-kingdoms-remaster/actions/runs/53120043408)).*

Names with `ml` or `confidence` in the reports are guesses of machine learning. New programs without a signature get them easily.
<!-- /virustotal -->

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

GitHub does this for every release, see [build.yml](.github/workflows/build.yml): a tag `v<version>` builds, tests and publishes. To do it yourself you need Windows, Git Bash and 64-bit Python 3.12. The C++ compiler is Zig from the Python packages, the C# compiler comes with Windows.

```
python -m venv venv
venv/Scripts/pip install -r requirements.txt
PYTHON=venv/Scripts/python ./build.sh
venv/Scripts/python installer/build.py dxvk installer/set dist
```

`dxvk` is a folder with `d3d11.dll` and `dxgi.dll` from `x32` of a [DXVK release](https://github.com/doitsujin/dxvk/releases) and its `LICENSE`. `installer/set` lists what is where in the packed textures. The result is `dist/Setup.exe`. It downloads the textures from the latest release, so every release carries the files `TAK-Remaster-textures-*.bin`.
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
