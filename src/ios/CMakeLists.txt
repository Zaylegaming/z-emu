add_executable(citra_ios
    app.h
    app_utils.mm
    controls_view.mm
    emulation.cpp
    emulation.h
    game_view_controller.mm
    library_view_controller.mm
    main.mm
    multiplayer.cpp
    multiplayer.h
    multiplayer_view_controller.mm
    settings_view_controller.mm
    software_keyboard.mm
)

set_target_properties(citra_ios PROPERTIES OUTPUT_NAME "z-emu")

target_compile_options(citra_ios PRIVATE "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")
target_link_libraries(citra_ios PRIVATE audio_core citra_common citra_core input_common network video_core)
target_link_libraries(citra_ios PRIVATE ${PLATFORM_LIBRARIES} Threads::Threads)
target_link_libraries(citra_ios PRIVATE
    "-framework AVFoundation"
    "-framework AudioToolbox"
    "-framework CoreGraphics"
    "-framework Foundation"
    "-framework GameController"
    "-framework IOSurface"
    "-framework Metal"
    "-framework QuartzCore"
    "-framework UIKit"
    "-framework UniformTypeIdentifiers"
)
# Leave out the code that the app does not use.
target_link_options(citra_ios PRIVATE -Wl,-dead_strip)

set(DIST_DIR "${PROJECT_SOURCE_DIR}/dist/apple/ios")
set(IOS_RESOURCES
    "${DIST_DIR}/AppIcon60x60@2x.png"
    "${DIST_DIR}/AppIcon60x60@3x.png"
    "${DIST_DIR}/AppIcon76x76@2x~ipad.png"
    "${DIST_DIR}/AppIcon83.5x83.5@2x~ipad.png"
    "${PROJECT_SOURCE_DIR}/LICENSE.txt"
)
target_sources(citra_ios PRIVATE ${IOS_RESOURCES})

# French texts of the questions that the system asks
set(FRENCH_TEXTS "${DIST_DIR}/fr.lproj/InfoPlist.strings")
set_source_files_properties("${FRENCH_TEXTS}" PROPERTIES MACOSX_PACKAGE_LOCATION "fr.lproj")
target_sources(citra_ios PRIVATE "${FRENCH_TEXTS}")

if (CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
    set(IOS_PLATFORM_NAME "iPhoneSimulator")
else()
    set(IOS_PLATFORM_NAME "iPhoneOS")
endif()

include(GenerateBuildInfo)
set(SRC_DIR "${PROJECT_SOURCE_DIR}")
generate_build_info()
set_target_properties(citra_ios PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${DIST_DIR}/Info.plist.in"
    MACOSX_BUNDLE_BUNDLE_NAME "Z Emu"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.z-emu.zemu"
    # iOS only accepts numbers here. The settings screen has the exact version.
    MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0.0"
    MACOSX_BUNDLE_COPYRIGHT "GPLv3 or any later version"
    RESOURCE "${IOS_RESOURCES}"
)
