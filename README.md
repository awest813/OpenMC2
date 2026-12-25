# [Mech Commander 2](https://alariq.github.io/mc2-website/) open source engine + Linux port.
[website](https://alariq.github.io/mc2-website/)

This port is an open source implementation of a closed MC2 engine code using available interface (.h) files.
Currently game can be run on both Linux and Windows in 64bit mode.
Fixed a lot of bugs (including ones present in original game).
The sound system does everything the game uses (volume, panning, loops, streamed music and speech, movie sound). 3D sound, doppler and
reverb of the original sound library are not implemented: the game never asks for them.


## !NB: 
as russia conducts war in Ukraine I have limited time to support this project until we will get rid of the orcs.

## Disclaimer:
I consider this project finished for now, there is a lot more to do for someone who wants to improve the game, but all functionality (except networking) is implemented and I've passed the game on my Linux box. Also found original game bugs and crashes are fixed.

## AI policy: 
This project has 0% LLM code and AIs (such as Claude, ChatGPT and other LLMs) are not welcome here. I have limited time for it and even less time and desire to dig through AI-generated stuff. This is a personal hobby project which started because I love retro games and coding - not using LLMs. It is ok if you use LLMs to help you figure out an issue or help with the code, but you need to understand what you are doing, not just throwing promts at it until it "works".

## TODO: 
* fix remaining memory leaks (finish implementation of memory heaps)
* ~~make nice data packs, so not only me can play the game :-)~~ (see [data repo](https://github.com/alariq/mc2srcdata) )
* ~~actually finish all missions in the game~~
* make sure no files are created outside of user directory
* reduce draw calls number
* ~~reimplement/optimize priority queue~~ (done: O(1) lookups)
* finish moving lighting to shaders (move whole lighting there, not only shader-based drawing of CPU-prelit vertices like I do now)
* Update graphics to ~~2018~~ ~~2020~~ 2021
* Movies support
* Implement network support?
* Editor?
* I am sure there is more

### Settings and save games
`options.cfg` and the save games are kept per user, not in the game directory:
`~/.mechcommander2` on Linux (`$XDG_CONFIG_HOME/.mechcommander2` if that is set) and
`%USERPROFILE%\.mechcommander2` on Windows. An `options.cfg` left in the game directory by an older
version is copied there on the first start.

File names in the game data can be in any case on Linux: a path that does not exist as written is
looked up ignoring case.

### Display options
The game keeps its aspect ratio when the window or screen has a different one (black bars on the
sides or top/bottom). "More options" on the graphics page of the options screen (or F2 there) has the settings
this port adds, with the usual values. They are in `options.cfg` (in the `MechCommander2` block), which takes others as well:

* `b StretchToFit = TRUE` stretches the picture to fill the window instead
* `l VSync = 0` turns vsync off (`1` on, the default; `-1` adaptive)
* `l MaxFrameRate = 144` caps the frame rate (`0`, the default, means no cap)
* `l ResolutionX` / `l ResolutionY` can be any size from 640x480 up, e.g. 2560 and 1440
* `l UIScale = 150` makes the interface bigger, in percent of its normal size (`100`, the default, is one game pixel
  per screen pixel; `0` picks a size which fits the screen). The 3D view is still drawn with all pixels of the screen
* `l FixedTimestep = 30` runs the game logic in steps of a constant length, this many (10 to 240) per second.
  Frames are not drawn more often than that. `0`, the default, is the original's behaviour: one step per frame
* `l AntiAlias = 4` smooths edges with this many samples per pixel (`0`, the default, is off)
* `l Mipmaps = 1` smooths distant textures, except those the original excluded. `2` includes them, `0`, the default, is off
* `l Anisotropy = 8` keeps mipmapped ground textures sharp at flat angles (2 to 16; `0`, the default, is off). Needs `Mipmaps`
* `l AudioRate = 48000` is the output sample rate, `22050` is what the original used

`AntiAlias`, `Mipmaps` and `AudioRate` take effect when the game is started again. The interface size can't be
changed during a mission.

### Licensing
* Original game was released under Shared Source Limited Permission License (please refer to EULA.txt)
* My code is licenced under GPL v.3 (see license.txt)
* All third party libraries use their own licenses


Ready to run packages
=====================

Released versions are on the "Releases" page on GitHub.
Every run of the CI workflow (the "Actions" tab on GitHub, sign in to download) makes these packages.
They have the program without the game data:

* `openmc2-windows-x64`: extract it, and put the contents of the folder in it into the folder with the game data. Start `mc2.exe`
* `openmc2-linux-x64-appimage`, `openmc2-linux-arm64-appimage`: extract it, put the AppImage into the folder with the
  game data, make it executable (`chmod +x`) and start it. Needs glibc 2.35 or newer (Ubuntu 22.04, Debian 12, Fedora 36)

The program looks for the game data in the current directory, then next to the AppImage or `mc2.exe`. The environment
variable `MC2_DATA_DIR` names another folder. `mc2 --version` shows what was found where.
Fonts of the retail game (`*.d3f`) are used if they are in `assets/graphics` of the game data.

How to make the game data is described under "Building data" in the build manuals below; the tools for it are in the
`mc2-windows-x64-msvc` and `mc2-linux-*` downloads.

The first start only checks the graphics card and ends, start the game again after it.

To release a version, push a tag that starts with `v`: `git tag v0.1 && git push origin v0.1`. If all builds and tests
succeed, CI publishes the packages under that name (as a pre-release if there is a `-` in it, like `v0.1-beta1`).

To make the packages yourself: `packaging/make_appimage.sh build/relwithdebinfo` on Linux,
`cpack --config build/windows-msvc/CPackConfig.cmake -C RelWithDebInfo` on Windows.


Building on Windows
===================

Updated detailed build manual for Windows can be found in `BUILD-WIN.md`


Building on Linux
=================

Updated detailed build manual for Linux can be found in `BUILD-LINUX.md`
