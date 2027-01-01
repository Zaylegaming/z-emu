# The emulation core of melonDS, without its window, its OpenGL renderers and its network code. The
# build files of melonDS itself are made for the whole program.
set(MELONDS_SRC "${CMAKE_CURRENT_SOURCE_DIR}/melonDS/src")

add_library(melonds STATIC EXCLUDE_FROM_ALL
    "${MELONDS_SRC}/ARCodeFile.cpp"
    "${MELONDS_SRC}/ARDatabaseDAT.cpp"
    "${MELONDS_SRC}/AREngine.cpp"
    "${MELONDS_SRC}/ARM.cpp"
    "${MELONDS_SRC}/ARMInterpreter.cpp"
    "${MELONDS_SRC}/ARMInterpreter_ALU.cpp"
    "${MELONDS_SRC}/ARMInterpreter_Branch.cpp"
    "${MELONDS_SRC}/ARMInterpreter_LoadStore.cpp"
    "${MELONDS_SRC}/CP15.cpp"
    "${MELONDS_SRC}/CRC32.cpp"
    "${MELONDS_SRC}/DMA.cpp"
    "${MELONDS_SRC}/DMA_Timings.cpp"
    "${MELONDS_SRC}/DSi.cpp"
    "${MELONDS_SRC}/DSi_AES.cpp"
    "${MELONDS_SRC}/DSi_Camera.cpp"
    "${MELONDS_SRC}/DSi_DSP.cpp"
    "${MELONDS_SRC}/DSi_I2C.cpp"
    "${MELONDS_SRC}/DSi_I2S.cpp"
    "${MELONDS_SRC}/DSi_NAND.cpp"
    "${MELONDS_SRC}/DSi_NDMA.cpp"
    "${MELONDS_SRC}/DSi_NWifi.cpp"
    "${MELONDS_SRC}/DSi_SD.cpp"
    "${MELONDS_SRC}/DSi_SPI_TSC.cpp"
    "${MELONDS_SRC}/DSP_HLE/AACUcode.cpp"
    "${MELONDS_SRC}/DSP_HLE/G711Ucode.cpp"
    "${MELONDS_SRC}/DSP_HLE/GraphicsUcode.cpp"
    "${MELONDS_SRC}/DSP_HLE/UcodeBase.cpp"
    "${MELONDS_SRC}/FATIO.cpp"
    "${MELONDS_SRC}/FATStorage.cpp"
    "${MELONDS_SRC}/FreeBIOS.cpp"
    "${MELONDS_SRC}/GBACart.cpp"
    "${MELONDS_SRC}/GBACartMotionPak.cpp"
    "${MELONDS_SRC}/GPU.cpp"
    "${MELONDS_SRC}/GPU2D.cpp"
    "${MELONDS_SRC}/GPU2D_Soft.cpp"
    "${MELONDS_SRC}/GPU3D.cpp"
    "${MELONDS_SRC}/GPU3D_Soft.cpp"
    "${MELONDS_SRC}/GPU3D_Texcache.cpp"
    "${MELONDS_SRC}/Mic.cpp"
    "${MELONDS_SRC}/NDS.cpp"
    "${MELONDS_SRC}/NDSCart.cpp"
    "${MELONDS_SRC}/NDSCartR4.cpp"
    "${MELONDS_SRC}/ROMList.cpp"
    "${MELONDS_SRC}/RTC.cpp"
    "${MELONDS_SRC}/SPI.cpp"
    "${MELONDS_SRC}/SPI_Firmware.cpp"
    "${MELONDS_SRC}/SPU.cpp"
    "${MELONDS_SRC}/Savestate.cpp"
    "${MELONDS_SRC}/Utils.cpp"
    "${MELONDS_SRC}/Wifi.cpp"
    "${MELONDS_SRC}/WifiAP.cpp"

    "${MELONDS_SRC}/blip-buf/blip_buf.c"
    "${MELONDS_SRC}/fatfs/ff.c"
    "${MELONDS_SRC}/fatfs/ffsystem.c"
    "${MELONDS_SRC}/fatfs/ffunicode.c"
    "${MELONDS_SRC}/sha1/sha1.c"
    "${MELONDS_SRC}/tiny-AES-c/aes.c"
    "${MELONDS_SRC}/xxhash/xxhash.c"

    # The DSP of the DSi. Z Emu has its own copy of this library for the 3DS, at another version.
    "${MELONDS_SRC}/teakra/src/ahbm.cpp"
    "${MELONDS_SRC}/teakra/src/apbp.cpp"
    "${MELONDS_SRC}/teakra/src/btdmp.cpp"
    "${MELONDS_SRC}/teakra/src/disassembler.cpp"
    "${MELONDS_SRC}/teakra/src/dma.cpp"
    "${MELONDS_SRC}/teakra/src/memory_interface.cpp"
    "${MELONDS_SRC}/teakra/src/mmio.cpp"
    "${MELONDS_SRC}/teakra/src/processor.cpp"
    "${MELONDS_SRC}/teakra/src/teakra.cpp"
    "${MELONDS_SRC}/teakra/src/timer.cpp"
)

# The recompiler. iOS does not let apps create code, and melonDS does not support Intel Macs.
if ((ARCHITECTURE STREQUAL "x86_64" AND NOT APPLE) OR (ARCHITECTURE STREQUAL "arm64" AND NOT IOS))
    target_sources(melonds PRIVATE
        "${MELONDS_SRC}/ARM_InstrInfo.cpp"
        "${MELONDS_SRC}/ARMJIT.cpp"
        "${MELONDS_SRC}/ARMJIT_Global.cpp"
        "${MELONDS_SRC}/ARMJIT_Memory.cpp"
        "${MELONDS_SRC}/dolphin/CommonFuncs.cpp"
    )
    if (ARCHITECTURE STREQUAL "x86_64")
        target_sources(melonds PRIVATE
            "${MELONDS_SRC}/ARMJIT_x64/ARMJIT_ALU.cpp"
            "${MELONDS_SRC}/ARMJIT_x64/ARMJIT_Branch.cpp"
            "${MELONDS_SRC}/ARMJIT_x64/ARMJIT_Compiler.cpp"
            "${MELONDS_SRC}/ARMJIT_x64/ARMJIT_Linkage.S"
            "${MELONDS_SRC}/ARMJIT_x64/ARMJIT_LoadStore.cpp"
            "${MELONDS_SRC}/dolphin/x64ABI.cpp"
            "${MELONDS_SRC}/dolphin/x64CPUDetect.cpp"
            "${MELONDS_SRC}/dolphin/x64Emitter.cpp"
        )
    else()
        target_sources(melonds PRIVATE
            "${MELONDS_SRC}/ARMJIT_A64/ARMJIT_ALU.cpp"
            "${MELONDS_SRC}/ARMJIT_A64/ARMJIT_Branch.cpp"
            "${MELONDS_SRC}/ARMJIT_A64/ARMJIT_Compiler.cpp"
            "${MELONDS_SRC}/ARMJIT_A64/ARMJIT_Linkage.S"
            "${MELONDS_SRC}/ARMJIT_A64/ARMJIT_LoadStore.cpp"
            "${MELONDS_SRC}/dolphin/Arm64Emitter.cpp"
            "${MELONDS_SRC}/dolphin/MathUtil.cpp"
        )
    endif()
    # This changes the layout of classes, so the code that includes the headers needs it too.
    target_compile_definitions(melonds PUBLIC JIT_ENABLED)
    if (WIN32)
        # For the types of the functions to map memory that came with Windows 8. melonDS loads these
        # functions by itself.
        target_compile_definitions(melonds PRIVATE _WIN32_WINNT=_WIN32_WINNT_WIN8)
    endif()
endif()

set(melonDS_HOMEPAGE_URL "https://melonds.kuribo64.net")
set(melonDS_VERSION "1.1")
configure_file("${MELONDS_SRC}/version.h.in" "${CMAKE_CURRENT_BINARY_DIR}/version.h")

target_include_directories(melonds SYSTEM
    PUBLIC "${MELONDS_SRC}" "${CMAKE_CURRENT_BINARY_DIR}"
    PRIVATE "${MELONDS_SRC}/teakra/include"
)
set_target_properties(melonds PROPERTIES CXX_STANDARD 17 CXX_EXTENSIONS ON)

# Other libraries that end up in the same program have functions and classes with these names.
target_compile_definitions(melonds PRIVATE
    Teakra=melonDS_Teakra
    XXH_NAMESPACE=melonDS_
    blip_add_delta=melonDS_blip_add_delta
    blip_add_delta_fast=melonDS_blip_add_delta_fast
    blip_clear=melonDS_blip_clear
    blip_clocks_needed=melonDS_blip_clocks_needed
    blip_delete=melonDS_blip_delete
    blip_end_frame=melonDS_blip_end_frame
    blip_new=melonDS_blip_new
    blip_read_samples=melonDS_blip_read_samples
    blip_samples_avail=melonDS_blip_samples_avail
    blip_set_rates=melonDS_blip_set_rates
)

if (WIN32)
    target_compile_definitions(melonds PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(melonds PRIVATE ole32 ws2_32)
elseif (NOT APPLE AND NOT ANDROID)
    include(CheckLibraryExists)
    check_library_exists(rt shm_open "" MELONDS_NEEDS_LIBRT)
    if (MELONDS_NEEDS_LIBRT)
        target_link_libraries(melonds PRIVATE rt)
    endif()
endif()
if (NOT MSVC)
    target_compile_options(melonds PUBLIC -fwrapv)
endif()
