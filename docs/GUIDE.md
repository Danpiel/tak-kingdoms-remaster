# TAK Remaster: guide

*[По-русски](GUIDE.ru.md)*

* [What you need](#what-you-need)
* [Installing](#installing)
* [Textures 4x](#textures-4x)
* [The launcher and its modes](#the-launcher-and-its-modes)
* [Settings](#settings)
* [Updating and removing](#updating-and-removing)
* [When something doesn't work](#when-something-doesnt-work)
* [A file is in quarantine](#a-file-is-in-quarantine)
* [The settings file](#the-settings-file)
* [Installing without a window](#installing-without-a-window)
* [Known limits](#known-limits)

## What you need

* **Total Annihilation: Kingdoms from GOG, version 2.1.0.23** (it includes The Iron Plague): [page of the game](https://www.gog.com/game/total_annihilation_kingdoms). Other editions were not tested, and the installer says so when it finds one
* **64-bit Windows 11**. Windows 10 should work too, but was not tested
* A graphics card with Direct3D 11. The output through Vulkan needs a card and a driver of recent years
* About 11 GB of free space on the disk of the game, less than 30 MB without the textures 4x
* Internet for the textures 4x: a download of 5.8 GB

## Installing

1. Install the game from GOG and close it if it is running.
2. Download `Setup.exe` (11 MB) from the [latest release](https://github.com/Danpiel/tak-kingdoms-remaster/releases/latest) and start it.
   The file is not signed, so Windows may show "Windows protected your PC". If you downloaded it from the release page, choose **More info** and **Run anyway**.
3. Check the folder of the game. The installer usually finds it and says whether the version fits.
4. Choose what to install. **Textures 4x** is ticked already, they can also be fetched later.
5. Press **Install**.

![The installer](images/setup.png)

If the game is in a folder that only administrators can write to, the installer offers to restart with their rights.

The files of the game are not changed. The remaster puts `TAK Remaster.exe`, `glide3x.dll`, `takremaster.ini`, `takremaster-readme.txt` and the folder `takremaster` next to them. If there was another `glide3x.dll` already, the installer keeps it and puts it back when the remaster is removed.

## Textures 4x

They are ready made: the installer downloads 5.8 GB and unpacks them at once, block by block.

* **How long:** as long as your connection needs for 5.8 GB, about 10 minutes at 100 Mbit/s
* **It can be interrupted at any time**, with **Stop** or by closing the window. Press **Go on** or start `Setup.exe` later: it goes on where it stopped
* **Playing** meanwhile is possible. Close the game before the end, or the finished textures can't be put into its folder: then press **Go on** once more
* **Without internet:** download the files `TAK-Remaster-textures-1.bin`, `-2`, `-3` and so on from the same release on another computer and put them next to `Setup.exe`. The installer takes them from there
* **They open only with the game:** their key is made of `data.hpi` and `terrain.hpi` in its folder
* Don't share the unpacked textures: they are made from the pictures of the game

## The launcher and its modes

The shortcut **TAK Remaster**, or `TAK Remaster.exe` in the folder of the game. Three doors choose how the game starts:

| Mode | |
| --- | --- |
| **Remaster** | Textures 4x, sharp units and effects, scaling and all fixes |
| **Original graphics** | The graphics of the original game, but in high resolution, with scaling and all fixes |
| **Original game** | The remaster isn't loaded: everything as before the installation |

The choice is remembered and also counts for the game's own shortcut. Keys: the arrows choose, Enter plays, F2 opens the settings, Esc closes.

![Settings in the launcher](images/settings.jpg)

## Settings

The round button in the launcher. Settings take effect when the game is started again.

| Setting | |
| --- | --- |
| **Resolution** | Size of the picture. If it is larger than the monitor, it is scaled down to the screen |
| **Interface scale** | Panels, buttons, fonts, menus and the pointer. Automatic: ×2 at 1440p, ×3 at 4K |
| **Battlefield scale** | Smaller: you see more of the map. Larger: everything is bigger |
| **Output** | Direct3D 11 or Vulkan |
| **Vertical sync** | Prevents tearing |
| **Ground, interface and objects, unit textures, effects 4x** | Every part of the textures can be switched off by itself |
| **Unit detail** | ×8 is the sharpest, but needs a fast processor. With few frames in large battles choose ×4 or ×2 |
| **Smoothing** | Soft edges when the picture is enlarged |
| **Smooth motion** | Units move without jerks. Turning stays as in the game |

In the mode "Original graphics" the textures 4x, the unit detail and the smoothing are off, whatever these settings say.

## Updating and removing

**New versions:** when the launcher starts, it asks GitHub for the number of the latest version, and shows a button **Update** if there is a newer one. The button opens the list of changes. If you agree, the remaster fetches the new installer, checks the signature of its author and updates itself. Without a valid signature nothing is installed. Nothing is downloaded without your consent. The installer tells you about a newer version too. Without internet everything works as usual. `Updates=0` in `takremaster.ini` turns the check in the launcher off.

**Update:** start the new `Setup.exe`. Settings and saved games stay, and textures that are there already are not downloaded again.

**Remove:** start `Setup.exe` or `takremaster\Uninstall.exe` in the folder of the game and press **Remove**. Only what the remaster added goes away. The files of the game and your saved games stay.

## When something doesn't work

* **The game doesn't start or the screen is black.** Change **Output** in the settings from Direct3D 11 to Vulkan or the other way round. Update the driver of the graphics card
* **An antivirus program has taken a file away.** See [A file is in quarantine](#a-file-is-in-quarantine)
* **The original game starts without the remaster.** Look in the launcher which door is chosen. The remaster needs Glide to be selected in the game: the launcher and the installer do that, by hand it is `ChooseRenderer.exe`, entry Voodoo Banshee / Voodoo3
* **Few frames in large battles.** Set **Unit detail** to ×4 or ×2
* **"The 4x textures only fit the GOG version".** `data.hpi` or `terrain.hpi` in the folder of the game are different, for example after a mod. Everything but the textures 4x works without them. In GOG Galaxy the game can be repaired
* **The textures are not complete.** Press **Go on** or start `Setup.exe` again: it fetches only what is missing
* **The game closed with an error.** Set `Log=1` in `takremaster.ini`, make it happen again and [report it](https://github.com/Danpiel/tak-kingdoms-remaster/issues) with `takremaster.log` from the folder of the game

## A file is in quarantine

The programs are new and not signed by a company, so an antivirus program can take them for malware. Microsoft Defender then moves a file to quarantine, for example `glide3x.dll` or `Setup.exe`, and the game starts without the remaster or not at all.

1. **Check the file first.** With the [GitHub CLI](https://cli.github.com) and `Setup.exe` at hand: `gh attestation verify Setup.exe --repo Danpiel/tak-kingdoms-remaster`. If it isn't confirmed, restore nothing and download `Setup.exe` anew from the [release page](https://github.com/Danpiel/tak-kingdoms-remaster/releases/latest). Releases before 1.5.2 have no such record.
2. **Exclude the folder of the game**, otherwise Defender takes the file again: **Windows Security** → **Virus & threat protection** → **Manage settings** → **Add or remove exclusions** → **Add an exclusion** → **Folder**. Choose only the folder of the game, not the whole drive and not the downloads: Defender doesn't watch what happens in an excluded folder.
3. **Get the file back.** Start `Setup.exe` again: it puts back what is missing and keeps your settings. Or by hand: **Windows Security** → **Virus & threat protection** → **Protection history** → the entry with the file → **Actions** → **Restore**.

If `Setup.exe` itself is in quarantine, restore it the same way. When Defender reports it again, choose **Allow on device** in the new entry. The history only goes back two weeks, after that download the file again.

Other antivirus programs have a quarantine and exclusions too, look for them in their settings.

## The settings file

`takremaster.ini` in the folder of the game, every line is explained there. Only in this file:

| Line | |
| --- | --- |
| `[World] SmoothFog` | `1` = soft edges of the unexplored map and the fog of war, `0` = steps as in the original game |
| `[World] SelectionRing` | `1` = an even ring under selected units, `0` = as in the original game |
| `[Launcher] Language` | Language of the launcher: `auto`, `ru` or `en` |
| `[Debug] Log` | `1` = write the log `takremaster.log` |

The button **Back to the default values** in the launcher resets the settings.

## Installing without a window

```
Setup.exe --install "D:\Games\Total Annihilation Kingdoms"
Setup.exe --remove "D:\Games\Total Annihilation Kingdoms"
```

After `--install` and the folder you can add `--no-textures` (without the textures 4x), `--no-shortcuts` (no shortcut on the desktop) and `--again` (download the textures again).

## Known limits

* Tested on one computer: Windows 11, an AMD graphics card, the GOG version. Multiplayer was not tested
* Menus and other screens outside the battle stay 4:3 as the game intends, with black bars at the sides
* Movies and the minimap stay in their original resolution and are only smoothed
* The models of the units are the same: as many faces as before, with sharper outlines and pictures
