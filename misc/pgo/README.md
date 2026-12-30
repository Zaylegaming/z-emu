# Profile-guided optimization

`z-emu.profdata` tells the compiler which parts of the emulator run most, so that it can favor
them. It is used by release builds with Clang 18 and up (option `ENABLE_PGO`).

The profile only affects speed. Functions that changed since the recording, or that differ on
another platform, are compiled as usual.

## Recording it again

1. Build the libretro core on Linux x86-64 with Clang 18, `-DENABLE_LIBRETRO=ON`, `-DENABLE_PGO=OFF`
   and `-fprofile-instr-generate` in `CMAKE_C_FLAGS` and `CMAKE_CXX_FLAGS`.
2. Run programs with it, with the OpenGL and the Vulkan renderer. Set
   `LLVM_PROFILE_FILE=<directory>/%p.profraw`. The profile is written when the program exits.
3. Prepare the profile:

   ```sh
   llvm-profdata-18 merge -text -o recorded.txt <directory>/*.profraw
   python3 prepare.py recorded.txt prepared.txt
   llvm-profdata-18 merge -o z-emu.profdata prepared.txt
   ```

Use version 18 of the tools: the Android NDK cannot read the files of newer versions.

The `remap-*.txt` files give the names that functions have on the other platforms.
