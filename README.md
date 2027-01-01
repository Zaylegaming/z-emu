# Z Emu

**Z Emu** is a free and open-source emulator for Windows, macOS, Linux, Android and iOS, also available as a libretro
core (RetroArch, including on tvOS). It runs games of the Nintendo 3DS, the Nintendo DS and the Game Boy Advance.

It is a modified version of [Azahar](https://github.com/azahar-emu/azahar), which continues the legacy of **Citra**.
Z Emu is not made, checked or supported by the Azahar team: please don't report its problems to them.

*Z Emu is not affiliated with or endorsed by Nintendo.*

## Changes from Azahar

Z Emu started on 30 December 2026 from Azahar commit `ab42e9699edc0702d3b78ade53f749f832c2243f`.

- Titles of 4 GiB and more are supported.
- Game Boy Advance games (`.gba`) and Nintendo DS games (`.nds`) run in the same application, see below.
- Each game has its own save, even when two games have the same name or the same title ID, see below.
- The screens can be scaled up with AMD FSR 1.0 or NVIDIA Image Scaling, and the latency can be reduced with
  NVIDIA Reflex or AMD Anti-Lag, see below.
- The application, its files and its data directory are called Z Emu. Data from Azahar, Citra or Lime3DS can be
  imported on the first start.
- Friends can play together over the internet with a code, see below.
- The logo and icons are new.
- The update check is off, since Azahar's releases are not updates for Z Emu.

## Game Boy Advance and Nintendo DS games

They are in the game list with the ones of the 3DS, and use the same controls. No BIOS file is needed.

- **Controls**: the Circle Pad also works as the +Control Pad. In DS games, ZL blows into the microphone and holding ZR
  keeps the console closed.
- **Saves** are in the `gba_nds_saves` folder of the user data, in the `.sav` format that other emulators use. When a
  game starts for the first time, a `.sav` file with the same name next to the game is copied there. The name of a save
  ends with an ID that depends on the content of the game.
- **BIOS** files of your own console are used if they are in the `sysdata` folder: `gba_bios.bin`, `bios7.bin` and
  `bios9.bin`. DS games that are still encrypted need the last two.
- **Not supported**: games that only run on the DSi, wireless play, and cheats in these games.

## Saves

Games are told apart by their content, so a modified game does not share the save of the original. A game keeps its save
when its file is moved or renamed. Two identical copies of a game are the same game.

- When a game without a save starts, and there are saves of games with the same name or the same title ID, Z Emu asks
  whether to start with one of them or with a new game. To get the question again, delete the save of the game: its
  file on the GBA and the DS, or its folder with the content ID on the 3DS.
- On the 3DS, one game per title ID uses the usual folders of the SD card. The others have their saves in the
  `Z Emu/saves` folder of the SD card, by title ID and content ID. This includes the extra data.
- Save states are separate too.
- Updates, DLC, cheats, mods and the settings of a game are still shared by all games with the same title ID.

## Playing online

Games of the 3DS that have a local wireless mode can be played over the internet.

1. One player chooses Multiplayer, Invite Friends, and sends the invitation. It has a code of six characters.
2. The others choose Multiplayer, Join with a Code. On a phone, opening the invitation is enough.
3. Everybody starts the same game and uses its local wireless mode.

- The Z Emu of the player who invites runs the room, so it must stay open. Nobody has to open a port or to know an
  address.
- A small service helps the players to find each other, see [online-server](online-server). The game does not go through
  it: the players are connected directly, or with a relay when their networks do not allow that.
- On a computer, Create Room has more choices: a password, more players, the list of public rooms, and hiding the
  addresses. Without this, a player who looks for it can find the IP address of the others, as in most games where
  players are connected directly. With it, everything goes through the relay.

## NVIDIA and AMD technologies

They are all off by default.

- **AMD FSR 1.0 and NVIDIA Image Scaling** make the image sharper when the window is larger than the internal
  resolution. They run on the GPUs of all brands, with OpenGL and Vulkan. On a computer they are in Graphics,
  Enhancements, Screen Upscaling.
- **NVIDIA Reflex and AMD Anti-Lag** reduce the time between the controls and the image. They need Vulkan, a GPU of
  the brand and a driver that has `VK_NV_low_latency2` or `VK_AMD_anti_lag`. They are in Graphics, Advanced.
- **Frame generation** is a part of the drivers: NVIDIA Smooth Motion with Vulkan, and AMD Fluid Motion Frames. It is
  turned on for `z-emu.exe` in the application of the driver.
- **DLSS, and FSR 2 and later, are not included**: they need the motion of each pixel, which 3DS games do not give. The
  license of the DLSS SDK also does not allow its use in GPL software.

## Building

The build is the same as Azahar's, see its
[build instructions](https://github.com/azahar-emu/azahar/wiki/Building-From-Source).

## Minimum requirements

### Desktop

```
Operating System: Windows 10 (64-bit), MacOS 13.4 (Ventura), or modern 64-bit Linux
CPU: x86-64/ARM64 CPU (Windows for ARM not supported).
     Single core performance higher than 1,800 on Passmark.
     SSE4.2 required on x86_64.
GPU: OpenGL 4.3 or Vulkan 1.1 support
Memory: 2GB of RAM. 4GB is recommended
```

### Android

```
Operating System: Android 10.0+ (64-bit)
CPU: Snapdragon 835 SoC or better
GPU: OpenGL ES 3.2 or Vulkan 1.1 support
Memory: 2GB of RAM. 4GB is recommended
```

## License and credits

Z Emu is licensed under the GPLv3 or any later version, see [LICENSE.txt](LICENSE.txt). The emulator is
Copyright Citra Emulator Project / Azahar Emulator Project, and the copyright notices in the source files are theirs.

Game Boy Advance games run with [mGBA](https://github.com/mgba-emu/mgba) 0.10.5, Copyright Jeffrey Pfau, under the
[Mozilla Public License 2.0](https://mozilla.org/MPL/2.0/). Nintendo DS games run with
[melonDS](https://github.com/melonDS-emu/melonDS) 1.1, Copyright melonDS team, under the GPLv3 or any later version.
Both are unmodified, and their source code is in `externals`.

Online rooms use [libjuice](https://github.com/paullouisageneau/libjuice), Copyright Paul-Louis Ageneau, under the
Mozilla Public License 2.0, and the root certificates of Mozilla.

The shaders of Screen Upscaling are adapted from [AMD FidelityFX Super Resolution
1.0](https://github.com/GPUOpen-Effects/FidelityFX-FSR) and [NVIDIA Image
Scaling](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling), both under the MIT license (see `misc/licenses`).

The Z Emu logo replaces Azahar's.
