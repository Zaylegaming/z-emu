// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include "common/hash.h"
#include "common/logging/log.h"
#include "common/string_util.h"
#include "common/swap.h"
#include "core/core.h"
#include "core/handheld/icon.h"
#include "core/handheld/save.h"
#include "core/handheld/session.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/resource_limit.h"
#include "core/loader/handheld.h"
#include "core/loader/smdh.h"

namespace Loader {

namespace {

/// The largest games of each console. Larger files are something else.
constexpr u64 MaxGbaSize = 64 * 1024 * 1024;
constexpr u64 MaxNdsSize = 512 * 1024 * 1024;

/// The first half of the title IDs that these games get, so that they never are the one of a game
/// of the 3DS.
constexpr u64 GbaTitleIdHigh = 0x00474241; // "GBA"
constexpr u64 NdsTitleIdHigh = 0x004E4453; // "NDS"

/// How much is read at each end of a file to tell games apart.
constexpr std::size_t FingerprintSize = 64 * 1024;

/// How much is read at once to go through a whole file.
constexpr std::size_t HashBlockSize = 1024 * 1024;

/// The parts of the header of a GBA game that are the same in all games.
struct GbaHeader {
    std::array<u8, 3> entry_offset;
    u8 entry_opcode;
    INSERT_PADDING_BYTES(0xAE);
    u8 fixed_value;
    INSERT_PADDING_BYTES(0xD);
};
static_assert(sizeof(GbaHeader) == 0xC0);

constexpr u8 BranchOpcode = 0xEA;
constexpr u8 GbaFixedValue = 0x96;

struct NdsHeader {
    INSERT_PADDING_BYTES(0x20);
    u32_le arm9_offset;
    INSERT_PADDING_BYTES(0x44);
    u32_le banner_offset;
    INSERT_PADDING_BYTES(0xF2);
    u16_le checksum;
};
static_assert(sizeof(NdsHeader) == 0x160);

struct NdsBanner {
    u16_le version;
    INSERT_PADDING_BYTES(0x1E);
    Core::NdsIcon icon;
    /// In Japanese, English, French, German, Italian, Spanish, Chinese and Korean. Each one is the
    /// title on one or two lines, followed by the name of the publisher.
    std::array<std::array<char16_t, 0x80>, 8> titles;
};
static_assert(sizeof(NdsBanner) == 0xA40);

/// The number of titles that all banners have. Version 2 adds one, and version 3 another one.
constexpr std::size_t NdsBaseTitleCount = 6;
constexpr std::size_t NdsMinimumBannerSize = 0x840;

u16 Crc16(const void* data, std::size_t size) {
    const u8* bytes = static_cast<const u8*>(data);
    u16 crc = 0xFFFF;
    for (std::size_t i = 0; i < size; i++) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = crc & 1 ? crc >> 1 ^ 0xA001 : crc >> 1;
        }
    }
    return crc;
}

/// Reads a structure. What is after the end of the file is zero.
/// @param needed_size The part of the structure that must be in the file.
template <typename T>
bool ReadAt(FileUtil::IOFileBase& file, u64 offset, T& out, std::size_t needed_size = sizeof(T)) {
    std::memset(static_cast<void*>(&out), 0, sizeof(T));
    return file.Seek(static_cast<s64>(offset), SEEK_SET) &&
           file.ReadBytes(&out, sizeof(T)) >= needed_size;
}

/// Returns the name of a file without its folder and its extension.
std::string GetName(std::string path) {
#ifdef _WIN32
    std::replace(path.begin(), path.end(), '\\', '/');
#endif
    std::string name;
    Common::SplitPath(path, nullptr, &name, nullptr);
    return name;
}

template <std::size_t N>
void CopyText(std::array<char16_t, N>& out, std::u16string_view text) {
    out = {};
    // The last character stays zero.
    std::copy_n(text.begin(), std::min(text.size(), N - 1), out.begin());
}

void SetTitle(SMDH::Title& out, std::u16string_view title, std::u16string_view publisher) {
    CopyText(out.short_title, title);
    CopyText(out.long_title, title);
    CopyText(out.publisher, publisher);
}

/// Puts the lines of a title of a DS game where the 3DS has them.
void SetTitle(SMDH::Title& out, const std::array<char16_t, 0x80>& text) {
    std::u16string title{text.begin(), std::find(text.begin(), text.end(), u'\0')};
    std::erase(title, u'\r');
    std::u16string publisher;
    if (const auto last_line = title.rfind(u'\n'); last_line != std::u16string::npos) {
        publisher = title.substr(last_line + 1);
        title.resize(last_line);
    }
    std::replace(title.begin(), title.end(), u'\n', u' ');
    SetTitle(out, title, publisher);
}

} // namespace

AppLoader_Handheld::AppLoader_Handheld(Core::System& system_, FileUtil::IOFile&& file,
                                       FileType filetype_, const std::string& filepath_)
    : AppLoader(system_, std::move(file)), filetype{filetype_}, filepath{filepath_},
      name{GetName(GetReadablePath(filepath_))} {}

AppLoader_Handheld::~AppLoader_Handheld() = default;

FileType AppLoader_Handheld::IdentifyType(FileUtil::IOFileBase* file) {
    const u64 size = file->GetSize();

    NdsHeader nds_header;
    if (size <= MaxNdsSize && ReadAt(*file, 0, nds_header) && nds_header.arm9_offset < size &&
        nds_header.checksum == Crc16(&nds_header, offsetof(NdsHeader, checksum))) {
        return FileType::NDS;
    }

    GbaHeader gba_header;
    if (size <= MaxGbaSize && ReadAt(*file, 0, gba_header) &&
        gba_header.entry_opcode == BranchOpcode && gba_header.fixed_value == GbaFixedValue) {
        return FileType::GBA;
    }

    return FileType::Error;
}

ResultStatus AppLoader_Handheld::Load(std::shared_ptr<Kernel::Process>& process) {
    if (is_loaded) {
        return ResultStatus::ErrorAlreadyLoaded;
    }
    const u64 size = file->GetSize();
    if (size == 0 || size > (filetype == FileType::GBA ? MaxGbaSize : MaxNdsSize)) {
        return ResultStatus::ErrorInvalidFormat;
    }
    Handheld::Rom rom{static_cast<std::size_t>(size)};
    file->Seek(0, SEEK_SET);
    if (file->ReadBytes(rom.Data(), rom.Size()) != rom.Size()) {
        LOG_ERROR(Loader, "Could not read {}", filepath);
        return ResultStatus::Error;
    }

    Handheld::LoadResult result{};
    session = Core::HandheldSession::Create(
        system, filetype == FileType::GBA ? Handheld::Console::GBA : Handheld::Console::NDS,
        std::move(rom), GetHandheldSave()->Open(), result);
    switch (result) {
    case Handheld::LoadResult::Success:
        break;
    case Handheld::LoadResult::ErrorEncrypted:
        LOG_ERROR(Loader, "The game is encrypted, bios7.bin and bios9.bin are needed to run it");
        return ResultStatus::ErrorEncrypted;
    case Handheld::LoadResult::ErrorUnsupported:
        LOG_ERROR(Loader, "The game only runs on the DSi");
        return ResultStatus::ErrorInvalidFormat;
    case Handheld::LoadResult::ErrorInvalid:
        return ResultStatus::ErrorInvalidFormat;
    }

    // The rest of the system expects that there is an application. This one never runs.
    u64 title_id{};
    ReadProgramId(title_id);
    process = system.Kernel().CreateProcess(system.Kernel().CreateCodeSet(name, title_id));
    process->resource_limit =
        system.Kernel().ResourceLimit().GetForCategory(Kernel::ResourceLimitCategory::Application);

    is_loaded = true;
    return ResultStatus::Success;
}

std::unique_ptr<Core::HandheldSave> AppLoader_Handheld::GetHandheldSave() {
    return std::make_unique<Core::HandheldSave>(filetype == FileType::GBA ? Handheld::Console::GBA
                                                                          : Handheld::Console::NDS,
                                                filepath, name, GetContentId());
}

std::unique_ptr<Core::GameSave> AppLoader_Handheld::GetSave() {
    return GetHandheldSave();
}

u64 AppLoader_Handheld::GetContentId() {
    if (!content_id) {
        // Many modified games have the size of the original, and are the same at both ends. Only
        // the whole file tells them apart.
        std::vector<u8> block(HashBlockSize);
        std::vector<u64> hashes;
        file->Seek(0, SEEK_SET);
        while (const std::size_t size = file->ReadBytes(block.data(), block.size())) {
            hashes.push_back(Common::ComputeHash64(block.data(), size));
        }
        content_id = Common::ComputeHash64(hashes.data(), hashes.size() * sizeof(u64));
    }
    return *content_id;
}

std::unique_ptr<Core::HandheldSession> AppLoader_Handheld::TakeHandheldSession() {
    return std::move(session);
}

ResultStatus AppLoader_Handheld::ReadIcon(std::vector<u8>& buffer, bool prefer_update_icon) {
    SMDH smdh{};
    smdh.magic = FileUtil::MakeMagic('S', 'M', 'D', 'H');
    // All regions.
    smdh.region_lockout = 0x7FFFFFFF;
    smdh.flags.visible.Assign(1);

    const std::u16string file_name =
        Common::UTF8ToUTF16(name.empty() ? GetFileTypeString(filetype) : name);
    for (auto& title : smdh.titles) {
        SetTitle(title, file_name, {});
    }

    NdsHeader header;
    NdsBanner banner;
    if (filetype == FileType::NDS && ReadAt(*file, 0, header) && header.banner_offset != 0 &&
        ReadAt(*file, header.banner_offset, banner, NdsMinimumBannerSize) && banner.version != 0) {
        const std::size_t title_count = std::min<std::size_t>(
            NdsBaseTitleCount + (banner.version & 0xFF) - 1, banner.titles.size());
        for (std::size_t i = 0; i < smdh.titles.size(); i++) {
            // The first languages of the 3DS are the ones of the DS, in the same order.
            const auto& text = banner.titles[i < title_count ? i : 1];
            if (text[0] != u'\0' && text[0] != u'\xFFFF') {
                SetTitle(smdh.titles[i], text);
            }
        }
        Core::DrawIcon(smdh, banner.icon);
    } else {
        Core::DrawIcon(smdh,
                       filetype == FileType::GBA ? Handheld::Console::GBA : Handheld::Console::NDS);
    }

    buffer.resize(sizeof(SMDH));
    std::memcpy(buffer.data(), &smdh, sizeof(SMDH));
    return ResultStatus::Success;
}

ResultStatus AppLoader_Handheld::ReadProgramId(u64& out_program_id) {
    if (!program_id) {
        // These games have an ID in their header, but modified games keep the one of the original.
        const u64 size = file->GetSize();
        std::vector<u8> data(std::min<u64>(size, FingerprintSize));
        std::vector<u8> end(data.size());
        file->Seek(0, SEEK_SET);
        if (size == 0 || file->ReadBytes(data.data(), data.size()) != data.size()) {
            return ResultStatus::Error;
        }
        file->Seek(static_cast<s64>(size - end.size()), SEEK_SET);
        if (file->ReadBytes(end.data(), end.size()) != end.size()) {
            return ResultStatus::Error;
        }
        data.insert(data.end(), end.begin(), end.end());
        const u64 hash = Common::ComputeHash64(data.data(), data.size()) ^ size;
        const u64 high = filetype == FileType::GBA ? GbaTitleIdHigh : NdsTitleIdHigh;
        program_id = high << 32 | static_cast<u32>(hash ^ hash >> 32);
    }
    out_program_id = *program_id;
    return ResultStatus::Success;
}

ResultStatus AppLoader_Handheld::ReadTitle(std::string& title, bool prefer_update_title) {
    std::vector<u8> buffer;
    ReadIcon(buffer, prefer_update_title);
    SMDH smdh;
    std::memcpy(&smdh, buffer.data(), sizeof(SMDH));
    const auto& text = smdh.GetShortTitle(SMDH::TitleLanguage::English);
    title = Common::UTF16ToUTF8(
        std::u16string{text.begin(), std::find(text.begin(), text.end(), u'\0')});
    return ResultStatus::Success;
}

} // namespace Loader
