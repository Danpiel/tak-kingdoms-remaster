# What Setup.exe contains from others

The code of this project is under the MIT licence (`LICENSE`). `Setup.exe` also brings these parts along, unchanged. Their licence texts are inside it and end up in the folder `takremaster\licenses` of the game.

| Part | Used for | Licence |
|---|---|---|
| [DXVK](https://github.com/doitsujin/dxvk) 3.2.1, 32-bit `d3d11.dll` and `dxgi.dll` | the Vulkan output | zlib, `takremaster\dxvk\LICENSE` |
| [Python](https://www.python.org) 3.12 | runs the texture tools, removed after the installation | PSF |
| [NumPy](https://numpy.org) | texture tools | BSD-3-Clause and others |
| [OpenCV](https://github.com/opencv/opencv-python) with FFmpeg | texture tools, reading the game's Bink movies | Apache 2.0, FFmpeg: LGPL 2.1 |
| [Pillow](https://python-pillow.org) | texture tools | MIT-CMU |
| [etcpak](https://github.com/K0lb3/etcpak) for Python | packs the textures as BC1 and BC7 | MIT, BSD-3-Clause |
| [archspec](https://github.com/archspec/archspec) | needed by etcpak | Apache 2.0 or MIT |
| [realesrgan-ncnn-py](https://github.com/Final2x/realesrgan-ncnn-py) with [ncnn](https://github.com/Tencent/ncnn) | runs the network on the graphics card | BSD-3-Clause |
| Models `realesr-animevideov3-x4` and `realesrgan-x4plus` of [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) | enlarge the pictures | BSD-3-Clause |
| `msvcp140.dll`, `vcomp140.dll`, `vcruntime140.dll` | Microsoft Visual C++ runtime | redistributable files of Visual Studio |

Nothing of the game is included: no pictures, sounds, texts or programs of Total Annihilation: Kingdoms.
