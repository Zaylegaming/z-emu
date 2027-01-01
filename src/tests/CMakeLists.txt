add_executable(tests
    common/bit_field.cpp
    common/file_util.cpp
    common/param_package.cpp
    common/slot_vector.cpp
    common/vector_math.cpp
    core/core_timing.cpp
    core/file_sys/ncch_container.cpp
    core/file_sys/path_parser.cpp
    core/game_save.cpp
    core/hle/kernel/hle_ipc.cpp
    core/memory/memory.cpp
    core/memory/vm_manager.cpp
    network/online.cpp
    precompiled_headers.h
    audio_core/hle/hle.cpp
    audio_core/hle/source.cpp
    audio_core/lle/lle.cpp
    audio_core/audio_fixures.h
    audio_core/decoder_tests.cpp
    video_core/pica_types.cpp
    video_core/shader.cpp
    audio_core/merryhime_3ds_audio/merry_audio/merry_audio.cpp
    audio_core/merryhime_3ds_audio/merry_audio/merry_audio.h
    audio_core/merryhime_3ds_audio/merry_audio/service_fixture.cpp
    audio_core/merryhime_3ds_audio/merry_audio/service_fixture.h
    audio_core/merryhime_3ds_audio/audio_test_biquad_filter.cpp
)

create_target_directory_groups(tests)

if (BSD STREQUAL "NetBSD")
    include(DisablePaxMprotect)
    disable_pax_mprotect(tests)
endif()

target_link_libraries(tests PRIVATE citra_common citra_core network video_core audio_core)
target_link_libraries(tests PRIVATE ${PLATFORM_LIBRARIES} catch2 json-headers nihstro-headers Threads::Threads)

if (ENABLE_LIBRETRO)
    target_sources(tests PRIVATE citra_libretro/video_views.cpp)
    target_link_libraries(tests PRIVATE $<TARGET_OBJECTS:citra_libretro_common> libretro)
    if (ENABLE_OPENGL)
        # citra_libretro/emu_window/libretro_window.h includes the GL headers.
        target_link_libraries(tests PRIVATE glad)
    endif()
endif()

# Only built when asked for. See misc/network-player.sh.
add_executable(network_player EXCLUDE_FROM_ALL network/player.cpp)
target_link_libraries(network_player PRIVATE citra_common network ${PLATFORM_LIBRARIES} Threads::Threads)

add_test(NAME tests COMMAND tests)
if(NOT ANDROID AND (CMAKE_SYSTEM_NAME STREQUAL CMAKE_HOST_SYSTEM_NAME))
    catch_discover_tests(tests)
endif()


if (CITRA_USE_PRECOMPILED_HEADERS)
    target_precompile_headers(tests PRIVATE precompiled_headers.h)
endif()

# Bundle in-place on MSVC so dependencies can be resolved by builds.
if (MSVC)
    include(BundleTarget)
    bundle_target_in_place(tests)
endif()
