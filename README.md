# Z Emu

**Z Emu** is a free and open-source Nintendo 3DS emulator for Windows, macOS, Linux and Android, also available as a
libretro core (RetroArch, including on iOS and tvOS).

It is a modified version of [Azahar](https://github.com/azahar-emu/azahar), which continues the legacy of **Citra**.
Z Emu is not made, checked or supported by the Azahar team: please don't report its problems to them.

*Z Emu is not affiliated with or endorsed by Nintendo.*

## Changes from Azahar

Z Emu started on 30 December 2026 from Azahar commit `ab42e9699edc0702d3b78ade53f749f832c2243f`.

- Titles of 4 GiB and more are supported.
- The application, its files and its data directory are called Z Emu. Data from Azahar, Citra or Lime3DS can be
  imported on the first start.
- The update check is off, since Azahar's releases are not updates for Z Emu.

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

The logo is the Azahar Emu Logo (c) 2024 by angyartanddraw and PabloMK7, licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
