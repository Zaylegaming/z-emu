// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <utility>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "core/handheld/save.h"

namespace Core {

namespace {

constexpr std::string_view Extension = ".sav";

/// The number of characters of a content ID.
constexpr std::size_t IdSize = 16;

/// Whether a file is `<name>.<content ID>.sav`.
bool IsSaveOfGameWithName(const std::string& file, const std::string& name) {
    if (file.size() != name.size() + 1 + IdSize + Extension.size() ||
        !file.starts_with(name + '.') || !file.ends_with(Extension)) {
        return false;
    }
    const std::string id = file.substr(name.size() + 1, IdSize);
    return id.find_first_not_of("0123456789ABCDEF") == std::string::npos;
}

} // namespace

HandheldSave::HandheldSave(Handheld::Console console, const std::string& rom_path,
                           std::string name_, u64 content_id)
    : folder{FileUtil::GetUserPath(FileUtil::UserPath::HandheldSavesDir) +
             (console == Handheld::Console::GBA ? "gba/" : "nds/")},
      name{std::move(name_)}, suffix{fmt::format(".{:016X}{}", content_id, Extension)},
      new_path{folder + (name.empty() ? "game" : name) + suffix},
      path_next_to_game{rom_path.substr(0, rom_path.rfind('.')) + std::string{Extension}} {}

std::vector<SaveSource> HandheldSave::GetSources() const {
    if (name.empty() || !Find().empty()) {
        return {};
    }

    std::vector<SaveSource> sources;
    const auto add = [&sources](SaveSource::Type type, std::string game_name,
                                const std::string& path) {
        // A game that never saved can have an empty file.
        if (FileUtil::Exists(path) && FileUtil::GetSize(path) != 0) {
            sources.push_back({
                .type = type,
                .game_name = std::move(game_name),
                .time = FileUtil::GetModificationTime(path),
                .location = path,
            });
        }
    };
    if (FileUtil::IsDirectory(folder)) {
        FileUtil::ForeachDirectoryEntry(
            nullptr, folder,
            [this, &add](u64*, const std::string& directory, const std::string& file) {
                if (IsSaveOfGameWithName(file, name)) {
                    add(SaveSource::Type::OtherGame, name, directory + file);
                }
                return true;
            });
    }
    add(SaveSource::Type::Shared, {}, folder + name + std::string{Extension});
    if (sources.empty()) {
        // The save next to the game is the only one, so there is nothing to choose.
        return sources;
    }
    add(SaveSource::Type::NextToGame, {}, path_next_to_game);
    // The most recent one is the most likely one.
    std::stable_sort(sources.begin(), sources.end(),
                     [](const auto& a, const auto& b) { return a.time > b.time; });
    return sources;
}

bool HandheldSave::StartWith(const SaveSource& source) {
    if (source.type == SaveSource::Type::Shared) {
        return FileUtil::Rename(source.location, new_path);
    }
    if (!FileUtil::CreateFullPath(new_path) || !FileUtil::Copy(source.location, new_path) ||
        FileUtil::GetSize(source.location) != FileUtil::GetSize(new_path)) {
        LOG_ERROR(Core, "Could not copy {} to {}", source.location, new_path);
        FileUtil::Delete(new_path);
        return false;
    }
    return true;
}

bool HandheldSave::StartEmpty() {
    return FileUtil::CreateFullPath(new_path) && FileUtil::CreateEmptyFile(new_path);
}

std::string HandheldSave::GetSaveFolder() const {
    return folder;
}

std::string HandheldSave::GetExtDataFolder() const {
    return {};
}

std::string HandheldSave::Open() {
    if (std::string path = Find(); !path.empty()) {
        return path;
    }
    const std::string shared_path = folder + name + std::string{Extension};
    if (!name.empty() && FileUtil::Exists(shared_path)) {
        if (!StartWith({.type = SaveSource::Type::Shared, .location = shared_path})) {
            return shared_path;
        }
    } else if (FileUtil::Exists(path_next_to_game)) {
        LOG_INFO(Core, "Copying the save that is next to the game");
        StartWith({.type = SaveSource::Type::NextToGame, .location = path_next_to_game});
    }
    return new_path;
}

std::string HandheldSave::Find() const {
    // This is the usual case, and faster than looking at all files.
    if (FileUtil::Exists(new_path)) {
        return new_path;
    }
    std::string path;
    if (FileUtil::IsDirectory(folder)) {
        FileUtil::ForeachDirectoryEntry(
            nullptr, folder,
            [this, &path](u64*, const std::string& directory, const std::string& file) {
                if (file.ends_with(suffix)) {
                    path = directory + file;
                }
                return true;
            });
    }
    return path;
}

} // namespace Core
