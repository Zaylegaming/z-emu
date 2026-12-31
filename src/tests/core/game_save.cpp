// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <filesystem>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "common/file_util.h"
#include "core/file_sys/archive_extsavedata.h"
#include "core/file_sys/archive_source_sd_savedata.h"
#include "core/game_save.h"
#ifdef ENABLE_HANDHELD
#include "core/handheld/save.h"
#endif

namespace {

using Type = Core::SaveSource::Type;

constexpr u64 TitleId = 0x0004000000123400;
constexpr u64 ExtDataId = 0x00001234;

/// An empty folder for the files of the user.
class UserFolder {
public:
    UserFolder()
        // Z Emu writes paths with slashes on Windows too.
        : path{(std::filesystem::temp_directory_path() / "z-emu-game-save-test").generic_string() +
               '/'},
          usual_sdmc{FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir)},
          usual_handheld_saves{FileUtil::GetUserPath(FileUtil::UserPath::HandheldSavesDir)} {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path + "sdmc");
        std::filesystem::create_directories(path + "gba_nds_saves");
        FileUtil::UpdateUserPath(FileUtil::UserPath::SDMCDir, path + "sdmc");
        FileUtil::UpdateUserPath(FileUtil::UserPath::HandheldSavesDir, path + "gba_nds_saves");
    }
    ~UserFolder() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::SDMCDir, usual_sdmc);
        FileUtil::UpdateUserPath(FileUtil::UserPath::HandheldSavesDir, usual_handheld_saves);
        std::filesystem::remove_all(path);
    }

    std::string path;

private:
    std::string usual_sdmc;
    std::string usual_handheld_saves;
};

void Write(const std::string& path, const std::string& text) {
    REQUIRE(FileUtil::CreateFullPath(path));
    REQUIRE(FileUtil::WriteStringToFile(false, path, text) == text.size());
}

std::string Read(const std::string& path) {
    std::string text;
    if (FileUtil::Exists(path)) {
        FileUtil::ReadFileToString(false, path, text);
    }
    return text;
}

Core::TitleSave MakeOriginal() {
    return {TitleId, ExtDataId, 1, "Games/Game.3ds"};
}

Core::TitleSave MakeModified() {
    return {TitleId, ExtDataId, 2, "Mods/Game.3ds"};
}

/// Where all games with the title ID had their save before they were told apart.
std::string GetUsualFile() {
    return FileSys::ArchiveSource_SDSaveData::GetSaveDataPathFor(
               FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir), TitleId) +
           "folder/save.bin";
}

std::string GetUsualExtDataFile() {
    return FileSys::GetExtDataPathFromId(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir),
                                         ExtDataId) +
           "user/extra.bin";
}

} // Anonymous namespace

TEST_CASE("TitleSave: games with the same title ID have their own save", "[core]") {
    const UserFolder user_folder;

    REQUIRE(MakeOriginal().GetSources().empty());
    REQUIRE(!MakeOriginal().Open());
    Write(MakeOriginal().GetSaveFolder() + "folder/save.bin", "original");
    REQUIRE(Read(GetUsualFile()) == "original");

    // The other game can get a copy of the save.
    const auto sources = MakeModified().GetSources();
    REQUIRE(sources.size() == 1);
    REQUIRE(sources[0].type == Type::OtherGame);
    REQUIRE(sources[0].game_name == "Games/Game.3ds");
    REQUIRE(sources[0].time != 0);

    // Without an answer, it starts with nothing.
    const auto folder = MakeModified().Open();
    REQUIRE(folder);
    REQUIRE(MakeModified().GetSaveFolder() == *folder + "data/00000001/");
    REQUIRE(Read(MakeModified().GetSaveFolder() + "folder/save.bin").empty());
    Write(MakeModified().GetSaveFolder() + "folder/save.bin", "modified");

    REQUIRE(Read(GetUsualFile()) == "original");
    REQUIRE(MakeOriginal().GetSources().empty());
    REQUIRE(!MakeOriginal().Open());
    REQUIRE(MakeModified().GetSources().empty());
    REQUIRE(MakeModified().Open() == folder);

    // The name of the file does not matter.
    Core::TitleSave renamed{TitleId, ExtDataId, 2, "Renamed.3ds"};
    REQUIRE(renamed.GetSources().empty());
    REQUIRE(renamed.Open() == folder);

    // A third game can choose.
    const auto more_sources = Core::TitleSave{TitleId, ExtDataId, 3, "Other.3ds"}.GetSources();
    REQUIRE(more_sources.size() == 2);
}

TEST_CASE("TitleSave: the first game that asks keeps the shared save", "[core]") {
    const UserFolder user_folder;
    Write(GetUsualFile(), "shared");

    const auto sources = MakeModified().GetSources();
    REQUIRE(sources.size() == 1);
    REQUIRE(sources[0].type == Type::Shared);

    SECTION("Because the user chose it") {
        REQUIRE(MakeModified().StartWith(sources[0]));
    }
    SECTION("Without a question") {
        REQUIRE(!MakeModified().Open());
    }
    REQUIRE(MakeModified().GetSources().empty());
    REQUIRE(!MakeModified().Open());
    REQUIRE(Read(MakeModified().GetSaveFolder() + "folder/save.bin") == "shared");

    REQUIRE(MakeOriginal().GetSources().size() == 1);
    REQUIRE(MakeOriginal().GetSources()[0].type == Type::OtherGame);
    REQUIRE(MakeOriginal().Open());
}

TEST_CASE("TitleSave: a new game does not touch the shared save", "[core]") {
    const UserFolder user_folder;
    Write(GetUsualFile(), "shared");

    REQUIRE(MakeModified().StartEmpty());
    REQUIRE(MakeModified().GetSources().empty());
    REQUIRE(MakeModified().Open());
    Write(MakeModified().GetSaveFolder() + "folder/save.bin", "modified");

    // The shared save is still there for the other game.
    const auto sources = MakeOriginal().GetSources();
    REQUIRE(sources.size() == 2);
    REQUIRE(!MakeOriginal().Open());
    REQUIRE(Read(MakeOriginal().GetSaveFolder() + "folder/save.bin") == "shared");
}

TEST_CASE("TitleSave: copies have everything, and are independent", "[core]") {
    const UserFolder user_folder;
    REQUIRE(!MakeOriginal().Open());
    Write(GetUsualFile(), "original");
    Write(GetUsualExtDataFile(), "extra");
    std::string metadata = MakeOriginal().GetSaveFolder();
    metadata.replace(metadata.size() - 1, 1, ".metadata");
    Write(metadata, "metadata");

    REQUIRE(MakeModified().StartWith(MakeModified().GetSources()[0]));
    REQUIRE(MakeModified().GetSources().empty());
    const auto folder = MakeModified().Open();
    REQUIRE(folder);
    REQUIRE(Read(*folder + "data/00000001/folder/save.bin") == "original");
    REQUIRE(Read(*folder + "data/00000001.metadata") == "metadata");
    REQUIRE(Read(MakeModified().GetExtDataFolder() + "user/extra.bin") == "extra");

    // A copy of a copy.
    Write(*folder + "data/00000001/folder/save.bin", "modified");
    Core::TitleSave third{TitleId, ExtDataId, 3, "Other.3ds"};
    for (const auto& source : third.GetSources()) {
        if (source.game_name == "Mods/Game.3ds") {
            REQUIRE(third.StartWith(source));
        }
    }
    REQUIRE(Read(third.GetSaveFolder() + "folder/save.bin") == "modified");
    REQUIRE(Read(third.GetExtDataFolder() + "user/extra.bin") == "extra");

    REQUIRE(Read(GetUsualFile()) == "original");
}

TEST_CASE("TitleSave: other titles are not concerned", "[core]") {
    const UserFolder user_folder;
    Write(GetUsualFile(), "other title");

    Core::TitleSave other{TitleId + 0x100, 0, 1, "Game.3ds"};
    REQUIRE(other.GetSources().empty());
    REQUIRE(!other.Open());
    REQUIRE(other.GetExtDataFolder().empty());

    REQUIRE(Core::TitleSave::IsSupported(TitleId));
    // A system application.
    REQUIRE(!Core::TitleSave::IsSupported(0x0004001000021000));
}

#ifdef ENABLE_HANDHELD

TEST_CASE("HandheldSave: games with the same file name have their own save", "[core]") {
    const UserFolder user_folder;
    constexpr auto Console = Handheld::Console::GBA;
    const std::string games = user_folder.path + "games/";
    const std::string saves = user_folder.path + "gba_nds_saves/gba/";
    Core::HandheldSave original{Console, games + "a/Game.gba", "Game", 1};
    Core::HandheldSave modified{Console, games + "b/Game.gba", "Game", 2};

    SECTION("New games") {
        REQUIRE(original.GetSources().empty());
        const std::string original_path = original.Open();
        Write(original_path, "original");
        REQUIRE(original_path == saves + "Game.0000000000000001.sav");

        const auto sources = modified.GetSources();
        REQUIRE(sources.size() == 1);
        REQUIRE(sources[0].type == Type::OtherGame);
        REQUIRE(modified.Open() == saves + "Game.0000000000000002.sav");
        REQUIRE(Read(modified.Open()).empty());

        REQUIRE(modified.StartWith(sources[0]));
        REQUIRE(Read(modified.Open()) == "original");
        Write(modified.Open(), "modified");
        REQUIRE(Read(original.Open()) == "original");
        REQUIRE(modified.GetSources().empty());

        // The name of the file does not matter.
        Core::HandheldSave renamed{Console, games + "c/Other.gba", "Other", 2};
        REQUIRE(renamed.GetSources().empty());
        REQUIRE(Read(renamed.Open()) == "modified");
    }

    SECTION("A save from before they were told apart") {
        Write(saves + "Game.sav", "shared");
        const auto sources = modified.GetSources();
        REQUIRE(sources.size() == 1);
        REQUIRE(sources[0].type == Type::Shared);

        SECTION("Goes to the first game") {
            REQUIRE(Read(modified.Open()) == "shared");
            REQUIRE(!FileUtil::Exists(saves + "Game.sav"));
            REQUIRE(original.GetSources().size() == 1);
            REQUIRE(original.GetSources()[0].type == Type::OtherGame);
            REQUIRE(Read(original.Open()).empty());
        }
        SECTION("Stays there if the user starts a new game") {
            REQUIRE(modified.StartEmpty());
            REQUIRE(modified.GetSources().empty());
            REQUIRE(Read(modified.Open()).empty());
            REQUIRE(Read(original.Open()) == "shared");
        }
    }

    SECTION("A save next to the game") {
        Write(games + "a/Game.sav", "next to the game");
        REQUIRE(original.GetSources().empty());
        REQUIRE(Read(original.Open()) == "next to the game");
        REQUIRE(Read(modified.Open()).empty());
        REQUIRE(FileUtil::Exists(games + "a/Game.sav"));
    }

    SECTION("Other names and other consoles are not concerned") {
        Write(original.Open(), "original");
        Core::HandheldSave longer{Console, games + "Game 2.gba", "Game 2", 3};
        REQUIRE(longer.GetSources().empty());
        Core::HandheldSave shorter{Console, games + "Gam.gba", "Gam", 4};
        REQUIRE(shorter.GetSources().empty());
        Core::HandheldSave ds{Handheld::Console::NDS, games + "Game.nds", "Game", 1};
        REQUIRE(ds.GetSources().empty());
        REQUIRE(Read(ds.Open()).empty());
    }
}

#endif
