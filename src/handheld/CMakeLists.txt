# Runs Game Boy Advance games with mGBA and Nintendo DS games with melonDS. Their headers and their
# compile definitions stay in this library, because some of them have the names of ours.
add_library(citra_handheld STATIC EXCLUDE_FROM_ALL
    gba_core.cpp
    gba_core.h
    handheld.cpp
    handheld.h
    nds_core.cpp
    nds_core.h
    nds_platform.cpp
    nds_platform.h
)

create_target_directory_groups(citra_handheld)
target_link_libraries(citra_handheld PRIVATE mgba melonds)
