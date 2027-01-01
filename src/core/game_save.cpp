// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "core/file_sys/archive_extsavedata.h"
#include "core/file_sys/archive_source_sd_savedata.h"
#include "core/game_save.h"

namespace Core {

namespace {

constexpr char OwnerFile[] = "owner.txt";
constexpr char GameFile[] = "game.txt";

/// The first line is the content ID of a game, and the second one its name.
struct GameRecord {
    std::string content_id;
    std::string name;
};

std::optional<GameRecord> ReadGame(const std::string& path) {
    std::string text;
    if (!FileUtil::Exists(path) || FileUtil::ReadFileToString(false, path, text) == 0) {
        return std::nullopt;
    }
    // Someone may have opened the file with an editor that writes other line ends.
    std::erase(text, '\r');
    const auto line_end = std::min(text.find('\n'), text.size());
    GameRecord record{text.substr(0, line_end), {}};
    if (line_end < text.size()) {
        record.name = text.substr(line_end + 1, text.find('\n', line_end + 1) - line_end - 1);
    }
    return record;
}

/// Returns when a file of a folder was last written, or nothing if the folder has no files.
std::optional<u64> GetLastWriteTime(const std::string& folder) {
    if (!FileUtil::IsDirectory(folder)) {
        return std::nullopt;
    }
    std::optional<u64> time;
    FileUtil::ForeachDirectoryEntry(
        nullptr, folder, [&time](u64*, const std::string& directory, const std::string& name) {
            const std::string path = directory + name;
            const auto entry_time = FileUtil::IsDirectory(path)
                                        ? GetLastWriteTime(path + '/')
                                        : std::make_optional(FileUtil::GetModificationTime(path));
            time = std::max(time, entry_time);
            return true;
        });
    return time;
}

std::string GetUsualFolder(u64 title_id) {
    return FileSys::ArchiveSource_SDSaveData::GetSaveDataPathFor(
        FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir), title_id);
}

std::string GetUsualExtDataFolder(u64 extdata_id) {
    return FileSys::GetExtDataPathFromId(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir),
                                         extdata_id);
}

} // namespace

TitleSave::TitleSave(u64 title_id_, u64 extdata_id_, u64 content_id_, std::string game_name_)
    : title_id{title_id_}, extdata_id{extdata_id_}, content_id{fmt::format("{:016X}", content_id_)},
      game_name{std::move(game_name_)},
      root{fmt::format("{}Z Emu/saves/{:016X}/", FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir),
                       title_id_)},
      folder{root + content_id + '/'} {
    // Titles can have several lines.
    std::replace(game_name.begin(), game_name.end(), '\n', ' ');
}

bool TitleSave::IsSupported(u64 title_id) {
    // Applications and demos. System titles keep their saves elsewhere, and exist only once.
    const u64 category = title_id >> 32;
    return category == 0x00040000 || category == 0x00040002;
}

std::vector<SaveSource> TitleSave::GetSources() const {
    const Place place = GetPlace();
    if (place == Place::Usual || place == Place::Own) {
        return {};
    }

    const auto owner = ReadGame(root + OwnerFile);
    std::vector<SaveSource> sources;
    if (const auto time = GetUsualSaveTime()) {
        sources.push_back({
            .type = owner ? SaveSource::Type::OtherGame : SaveSource::Type::Shared,
            .game_name = owner ? owner->name : std::string{},
            .time = *time,
        });
    }
    if (FileUtil::IsDirectory(root)) {
        FileUtil::ForeachDirectoryEntry(
            nullptr, root, [&sources](u64*, const std::string& directory, const std::string& name) {
                const std::string other_folder = directory + name + '/';
                const auto game = ReadGame(other_folder + GameFile);
                const auto time = game ? GetLastWriteTime(other_folder + "data/") : std::nullopt;
                const auto extdata_time =
                    game ? GetLastWriteTime(other_folder + "extdata/") : std::nullopt;
                if (time || extdata_time) {
                    sources.push_back({
                        .type = SaveSource::Type::OtherGame,
                        .game_name = game->name,
                        .time = *std::max(time, extdata_time),
                        .location = other_folder,
                    });
                }
                return true;
            });
    }
    // The most recent one is the most likely one.
    std::stable_sort(sources.begin(), sources.end(),
                     [](const auto& a, const auto& b) { return a.time > b.time; });
    return sources;
}

bool TitleSave::StartWith(const SaveSource& source) {
    if (source.type == SaveSource::Type::Shared) {
        return WriteGame(root + OwnerFile);
    }

    // A folder without its file about the game is what remains of a copy that did not finish.
    if (FileUtil::Exists(folder) && !FileUtil::DeleteDirRecursively(folder)) {
        return false;
    }
    bool is_copied;
    if (source.location.empty()) {
        std::string save_data = GetUsualFolder(title_id);
        is_copied = FileUtil::CopyDir(save_data, folder + "data/00000001/");
        save_data.pop_back();
        const std::string metadata = save_data + ".metadata";
        if (FileUtil::Exists(metadata)) {
            is_copied = is_copied && FileUtil::Copy(metadata, folder + "data/00000001.metadata");
        }
        if (extdata_id != 0) {
            is_copied = is_copied &&
                        FileUtil::CopyDir(GetUsualExtDataFolder(extdata_id),
                                          FileSys::GetExtDataPath(folder + "extdata/", extdata_id));
        }
    } else {
        is_copied = FileUtil::CopyDir(source.location + "data/", folder + "data/") &&
                    FileUtil::CopyDir(source.location + "extdata/", folder + "extdata/");
    }
    if (!is_copied || !WriteGame(folder + GameFile)) {
        LOG_ERROR(Core, "Could not copy a save to {}", folder);
        FileUtil::DeleteDirRecursively(folder);
        return false;
    }
    return true;
}

bool TitleSave::StartEmpty() {
    if (FileUtil::Exists(folder) && !FileUtil::DeleteDirRecursively(folder)) {
        return false;
    }
    return WriteGame(folder + GameFile);
}

TitleSave::Place TitleSave::GetPlace() const {
    if (FileUtil::Exists(folder + GameFile)) {
        return Place::Own;
    }
    const auto owner = ReadGame(root + OwnerFile);
    if (!owner) {
        return Place::NoneUsualIsFree;
    }
    return owner->content_id == content_id ? Place::Usual : Place::NoneUsualIsTaken;
}

std::string TitleSave::GetSaveFolder() const {
    const Place place = GetPlace();
    return place == Place::Usual || place == Place::NoneUsualIsFree ? GetUsualFolder(title_id)
                                                                    : folder + "data/00000001/";
}

std::string TitleSave::GetExtDataFolder() const {
    if (extdata_id == 0) {
        return {};
    }
    const Place place = GetPlace();
    return place == Place::Usual || place == Place::NoneUsualIsFree
               ? GetUsualExtDataFolder(extdata_id)
               : FileSys::GetExtDataPath(folder + "extdata/", extdata_id);
}

std::optional<std::string> TitleSave::Open() {
    switch (GetPlace()) {
    case Place::NoneUsualIsFree:
        WriteGame(root + OwnerFile);
        return std::nullopt;
    case Place::NoneUsualIsTaken:
        // Even if this does not work, the game must not write in the save of the other one.
        StartEmpty();
        return folder;
    case Place::Own:
        return folder;
    case Place::Usual:
        break;
    }
    return std::nullopt;
}

std::optional<u64> TitleSave::GetUsualSaveTime() const {
    auto time = GetLastWriteTime(GetUsualFolder(title_id));
    if (extdata_id != 0) {
        time = std::max(time, GetLastWriteTime(GetUsualExtDataFolder(extdata_id)));
    }
    return time;
}

bool TitleSave::WriteGame(const std::string& path) const {
    const std::string text = fmt::format("{}\n{}\n", content_id, game_name);
    if (!FileUtil::CreateFullPath(path) ||
        FileUtil::WriteStringToFile(false, path, text) != text.size()) {
        LOG_ERROR(Core, "Could not write {}", path);
        return false;
    }
    return true;
}

} // namespace Core
