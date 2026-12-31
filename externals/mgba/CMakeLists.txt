# mGBA, cut down to the Game Boy Advance core. The build files of mGBA itself set global flags and
# look for libraries that are not needed here.
set(MGBA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mgba")
set(MGBA_SRC "${MGBA_DIR}/src")

add_library(mgba STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_SOURCE_DIR}/version.c"

    "${MGBA_SRC}/arm/arm.c"
    "${MGBA_SRC}/arm/decoder-arm.c"
    "${MGBA_SRC}/arm/decoder-thumb.c"
    "${MGBA_SRC}/arm/decoder.c"
    "${MGBA_SRC}/arm/isa-arm.c"
    "${MGBA_SRC}/arm/isa-thumb.c"

    "${MGBA_SRC}/core/bitmap-cache.c"
    "${MGBA_SRC}/core/cache-set.c"
    "${MGBA_SRC}/core/cheats.c"
    "${MGBA_SRC}/core/config.c"
    "${MGBA_SRC}/core/core.c"
    "${MGBA_SRC}/core/input.c"
    "${MGBA_SRC}/core/interface.c"
    "${MGBA_SRC}/core/log.c"
    "${MGBA_SRC}/core/map-cache.c"
    "${MGBA_SRC}/core/serialize.c"
    "${MGBA_SRC}/core/sync.c"
    "${MGBA_SRC}/core/tile-cache.c"
    "${MGBA_SRC}/core/timing.c"

    "${MGBA_SRC}/gb/audio.c"

    "${MGBA_SRC}/gba/audio.c"
    "${MGBA_SRC}/gba/bios.c"
    "${MGBA_SRC}/gba/cart/ereader.c"
    "${MGBA_SRC}/gba/cart/gpio.c"
    "${MGBA_SRC}/gba/cart/matrix.c"
    "${MGBA_SRC}/gba/cart/vfame.c"
    "${MGBA_SRC}/gba/cheats.c"
    "${MGBA_SRC}/gba/cheats/codebreaker.c"
    "${MGBA_SRC}/gba/cheats/gameshark.c"
    "${MGBA_SRC}/gba/cheats/parv3.c"
    "${MGBA_SRC}/gba/core.c"
    "${MGBA_SRC}/gba/dma.c"
    "${MGBA_SRC}/gba/gba.c"
    "${MGBA_SRC}/gba/hle-bios.c"
    "${MGBA_SRC}/gba/input.c"
    "${MGBA_SRC}/gba/io.c"
    "${MGBA_SRC}/gba/memory.c"
    "${MGBA_SRC}/gba/overrides.c"
    "${MGBA_SRC}/gba/renderers/cache-set.c"
    "${MGBA_SRC}/gba/renderers/common.c"
    "${MGBA_SRC}/gba/renderers/software-bg.c"
    "${MGBA_SRC}/gba/renderers/software-mode0.c"
    "${MGBA_SRC}/gba/renderers/software-obj.c"
    "${MGBA_SRC}/gba/renderers/video-software.c"
    "${MGBA_SRC}/gba/savedata.c"
    "${MGBA_SRC}/gba/serialize.c"
    "${MGBA_SRC}/gba/sharkport.c"
    "${MGBA_SRC}/gba/sio.c"
    "${MGBA_SRC}/gba/sio/gbp.c"
    "${MGBA_SRC}/gba/sio/joybus.c"
    "${MGBA_SRC}/gba/timer.c"
    "${MGBA_SRC}/gba/video.c"

    "${MGBA_SRC}/util/circle-buffer.c"
    "${MGBA_SRC}/util/configuration.c"
    "${MGBA_SRC}/util/crc32.c"
    "${MGBA_SRC}/util/elf-read.c"
    "${MGBA_SRC}/util/formatting.c"
    "${MGBA_SRC}/util/gbk-table.c"
    "${MGBA_SRC}/util/hash.c"
    "${MGBA_SRC}/util/patch.c"
    "${MGBA_SRC}/util/patch-fast.c"
    "${MGBA_SRC}/util/patch-ips.c"
    "${MGBA_SRC}/util/patch-ups.c"
    "${MGBA_SRC}/util/png-io.c"
    "${MGBA_SRC}/util/string.c"
    "${MGBA_SRC}/util/table.c"
    "${MGBA_SRC}/util/vfs.c"
    "${MGBA_SRC}/util/vfs/vfs-fd.c"
    "${MGBA_SRC}/util/vfs/vfs-mem.c"

    "${MGBA_SRC}/third-party/blip_buf/blip_buf.c"
    "${MGBA_SRC}/third-party/inih/ini.c"
)
if (WIN32)
    target_sources(mgba PRIVATE
        "${MGBA_SRC}/platform/windows/memory.c"
        "${MGBA_SRC}/platform/windows/vfs-w32.c"
    )
    target_compile_definitions(mgba PRIVATE _WIN32_WINNT=0x0600 _GNU_SOURCE)
    target_link_libraries(mgba PUBLIC ws2_32 shlwapi)
else()
    target_sources(mgba PRIVATE
        "${MGBA_SRC}/platform/posix/memory.c"
        "${MGBA_SRC}/util/vfs/vfs-dirent.c"
    )
    if (APPLE)
        target_compile_definitions(mgba PRIVATE _DARWIN_C_SOURCE)
    else()
        target_compile_definitions(mgba PRIVATE _GNU_SOURCE)
    endif()
endif()

target_include_directories(mgba SYSTEM PUBLIC "${MGBA_DIR}/include" PRIVATE "${MGBA_SRC}")
set_target_properties(mgba PROPERTIES C_STANDARD 11 C_EXTENSIONS ON)

# These change the layout of structures and the declarations of functions, so the code that
# includes the headers needs them too.
target_compile_definitions(mgba PUBLIC
    BUILD_STATIC
    DISABLE_THREADING
    M_CORE_GBA
    MGBA_STANDALONE
    MINIMAL_CORE=2
)

# Check for functions and headers.
include(CheckFunctionExists)
include(CheckIncludeFiles)
foreach (function strdup strndup strlcpy vasprintf newlocale freelocale uselocale setlocale
                  localtime_r snprintf_l futimens futimes)
    string(TOUPPER "HAVE_${function}" have_function)
    check_function_exists(${function} MGBA_${have_function})
    if (MGBA_${have_function})
        target_compile_definitions(mgba PUBLIC ${have_function})
    endif()
endforeach()
# On Linux strtof_l is there, but it is not declared.
if (NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    check_function_exists(strtof_l MGBA_HAVE_STRTOF_L)
    if (MGBA_HAVE_STRTOF_L OR ANDROID)
        target_compile_definitions(mgba PUBLIC HAVE_STRTOF_L)
    endif()
endif()
if (APPLE OR (MGBA_HAVE_NEWLOCALE AND MGBA_HAVE_FREELOCALE))
    target_compile_definitions(mgba PUBLIC HAVE_LOCALE)
endif()
check_include_files("xlocale.h" MGBA_HAVE_XLOCALE)
if (MGBA_HAVE_XLOCALE)
    target_compile_definitions(mgba PUBLIC HAVE_XLOCALE)
endif()

# Other libraries that end up in the same program have functions with these names.
target_compile_definitions(mgba PRIVATE
    crc32=mgba_crc32
    ini_parse=mgba_ini_parse
    ini_parse_file=mgba_ini_parse_file
    ini_parse_stream=mgba_ini_parse_stream
    ini_parse_string=mgba_ini_parse_string
)
