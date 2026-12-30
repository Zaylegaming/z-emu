// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/alignment.h"
#include "common/common_types.h"
#include "common/file_util.h"
#include "core/file_sys/ncch_container.h"
#include "core/loader/loader.h"

namespace {

constexpr u64 MediaUnit = 0x200;
constexpr u64 NcchOffset = 0x4000;
constexpr u64 RomFSOffset = 0x1000; // Relative to the NCCH
constexpr u64 GiB = 1024ULL * 1024 * 1024;

struct IVFCLevel {
    u64_le offset;
    u64_le size;
    u32_le block_size_log2;
    u32_le reserved;
};

struct TestRom {
    std::string path;
    u64 level3_offset; // Relative to the RomFS region
    u64 level3_size;

    ~TestRom() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

u64 HashSize(u64 data_size) {
    return Common::AlignUp(data_size, 0x1000) / 0x1000 * 0x20;
}

std::array<u8, 16> MarkerAt(u64 offset) {
    std::array<u8, 16> marker{};
    std::memcpy(marker.data(), "AZAHAR!!", 8);
    std::memcpy(marker.data() + 8, &offset, sizeof(offset));
    return marker;
}

// Creates a sparse .cci whose main partition holds a RomFS with the given amount of data. Only the
// headers and the markers take up space on disk.
std::unique_ptr<TestRom> MakeRom(u64 data_size, const std::vector<u64>& marker_offsets) {
    auto rom = std::make_unique<TestRom>();
    rom->path = (std::filesystem::temp_directory_path() /
                 ("azahar_large_rom_" + std::to_string(data_size) + ".cci"))
                    .string();

    // The RomFS region is: IVFC header, master hash, level 3 (data), level 1, level 2 (hashes)
    const u64 level2_size = HashSize(data_size);
    const u64 level1_size = HashSize(level2_size);
    const u32 master_hash_size = static_cast<u32>(HashSize(level1_size));
    rom->level3_offset = Common::AlignUp(0x60ULL + master_hash_size, 0x1000);
    rom->level3_size = data_size;
    const u64 region_size =
        Common::AlignUp(rom->level3_offset + Common::AlignUp(data_size, 0x1000) +
                            Common::AlignUp(level1_size, 0x1000) + level2_size,
                        MediaUnit);
    const u64 ncch_size = RomFSOffset + region_size;

    NCSD_Header ncsd{};
    ncsd.magic = FileUtil::MakeMagic('N', 'C', 'S', 'D');
    ncsd.media_size = static_cast<u32>((NcchOffset + ncch_size) / MediaUnit);
    ncsd.partitions[0].offset = static_cast<u32>(NcchOffset / MediaUnit);
    ncsd.partitions[0].size = static_cast<u32>(ncch_size / MediaUnit);

    NCCH_Header ncch{};
    ncch.magic = FileUtil::MakeMagic('N', 'C', 'C', 'H');
    ncch.content_size = static_cast<u32>(ncch_size / MediaUnit);
    ncch.version = 2;
    ncch.no_crypto.Assign(1);
    ncch.romfs_offset = static_cast<u32>(RomFSOffset / MediaUnit);
    ncch.romfs_size = static_cast<u32>(region_size / MediaUnit);

    std::array<u8, 0x60> ivfc{};
    const u32 ivfc_magic = FileUtil::MakeMagic('I', 'V', 'F', 'C');
    const u32 ivfc_version = 0x10000;
    std::memcpy(ivfc.data(), &ivfc_magic, 4);
    std::memcpy(ivfc.data() + 4, &ivfc_version, 4);
    std::memcpy(ivfc.data() + 8, &master_hash_size, 4);
    const u64 level2_logical = Common::AlignUp(level1_size, 0x1000);
    const std::array<IVFCLevel, 3> levels{{
        {0, level1_size, 12, 0},
        {level2_logical, level2_size, 12, 0},
        {level2_logical + Common::AlignUp(level2_size, 0x1000), data_size, 12, 0},
    }};
    std::memcpy(ivfc.data() + 0xC, levels.data(), sizeof(levels));

    FileUtil::IOFile file(rom->path, "wb");
    REQUIRE(file.IsOpen());
    const auto write_at = [&file](u64 offset, const void* data, std::size_t size) {
        REQUIRE(file.Seek(static_cast<s64>(offset), SEEK_SET));
        REQUIRE(file.WriteBytes(static_cast<const u8*>(data), size) == size);
    };
    REQUIRE(file.Resize(NcchOffset + ncch_size));
    write_at(0, &ncsd, sizeof(ncsd));
    write_at(NcchOffset, &ncch, sizeof(ncch));
    write_at(NcchOffset + RomFSOffset, ivfc.data(), ivfc.size());
    for (const u64 offset : marker_offsets) {
        const auto marker = MarkerAt(offset);
        write_at(NcchOffset + RomFSOffset + rom->level3_offset + offset, marker.data(),
                 marker.size());
    }
    return rom;
}

void CheckRom(u64 data_size) {
    const std::vector<u64> offsets{0, data_size / 2, data_size - 16};
    const auto rom = MakeRom(data_size, offsets);

    FileSys::NCCHContainer container(rom->path);
    std::shared_ptr<FileSys::RomFSReader> romfs;
    REQUIRE(container.ReadRomFS(romfs, false) == Loader::ResultStatus::Success);
    CHECK(romfs->GetSize() >= data_size);

    for (const u64 offset : offsets) {
        INFO("offset " << offset);
        std::array<u8, 16> data{};
        CHECK(romfs->ReadFile(offset, data.size(), data.data()) == data.size());
        CHECK(data == MarkerAt(offset));

        // Reads bigger than the cache line take another path
        std::vector<u8> big(0x4000);
        const u64 big_offset = offset < big.size() ? 0 : offset + 16 - big.size();
        CHECK(romfs->ReadFile(big_offset, big.size(), big.data()) == big.size());
        CHECK(std::memcmp(big.data() + (offset - big_offset), MarkerAt(offset).data(), 16) == 0);
    }
}

} // namespace

TEST_CASE("NCCHContainer reads RomFS of any size", "[core][file_sys]") {
    SECTION("small") {
        CheckRom(64ULL * 1024 * 1024);
    }
    SECTION("just below 4 GiB") {
        CheckRom(4 * GiB - 64ULL * 1024 * 1024);
    }
    SECTION("4.39 GiB") {
        CheckRom(4 * GiB + 400ULL * 1024 * 1024);
    }
    SECTION("7 GiB") {
        CheckRom(7 * GiB);
    }
    SECTION("20 GiB") {
        CheckRom(20 * GiB);
    }
}
