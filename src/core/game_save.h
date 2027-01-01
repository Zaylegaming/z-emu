// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <string>
#include <vector>
#include "common/common_types.h"

namespace Core {

/// An existing save that a game can start with.
struct SaveSource {
    enum class Type {
        /// The one that all games with the same title or the same name shared before they were told
        /// apart. The first game that asks for it keeps it.
        Shared,
        /// The one of another game with the same title or the same name. The game gets a copy.
        OtherGame,
        /// A file that the user put next to the game. The game gets a copy.
        NextToGame,
    };

    Type type{};
    /// The name of the other game.
    std::string game_name;
    /// When the save was last written, in seconds since 1970, or 0 if this is unknown.
    u64 time{};
    /// Where the save is, for the GameSave that returned it.
    std::string location;
};

/**
 * The save of one game.
 *
 * Neither the name of the file of a game nor its title ID says which game it is: modified games
 * usually keep the ones of the original. That's why games are told apart by their content. A game
 * keeps its save when its file is moved or renamed.
 */
class GameSave {
public:
    virtual ~GameSave() = default;

    /**
     * Returns the saves of the games with the same title or the same name, as long as the game has
     * no save of its own. If there are any, only the user knows whether the game should start with
     * one of them, for example because it is a new version of the other game. Without an answer
     * from the user, the game starts with the shared save if there is one, and else with an empty
     * save.
     */
    virtual std::vector<SaveSource> GetSources() const = 0;

    /// Gives the game a save from GetSources. Returns false if it could not be copied.
    virtual bool StartWith(const SaveSource& source) = 0;

    /// Gives the game an empty save.
    virtual bool StartEmpty() = 0;

    /// Returns the folder where the save is, or where the game would create it.
    virtual std::string GetSaveFolder() const = 0;

    /// Returns the folder where the extra data is, or where the game would create it. Returns
    /// nothing if the game has no extra data.
    virtual std::string GetExtDataFolder() const = 0;
};

/**
 * The save of a game of the 3DS: its save data, and its extra data on the SD card.
 *
 * One game per title ID uses the usual folders of the emulated SD card, so that nothing changes for
 * games that are alone with their title ID. The other ones have a folder of their own:
 *
 *   sdmc/Z Emu/saves/<title ID>/owner.txt                  The game that uses the usual folders
 *   sdmc/Z Emu/saves/<title ID>/<content ID>/game.txt      The name of the game
 *   sdmc/Z Emu/saves/<title ID>/<content ID>/data/         Like title/<title ID>/data/
 *   sdmc/Z Emu/saves/<title ID>/<content ID>/extdata/      Like extdata/
 */
class TitleSave final : public GameSave {
public:
    /**
     * @param extdata_id The ID of the extra data of the game, or 0.
     * @param content_id What tells the game apart from the other ones with its title ID.
     * @param game_name The name to show to the user when another game could use the save.
     */
    TitleSave(u64 title_id, u64 extdata_id, u64 content_id, std::string game_name);

    /// Whether games with this title ID have saves that are worth telling apart.
    static bool IsSupported(u64 title_id);

    std::vector<SaveSource> GetSources() const override;
    bool StartWith(const SaveSource& source) override;
    bool StartEmpty() override;
    std::string GetSaveFolder() const override;
    std::string GetExtDataFolder() const override;

    /// Gives the game a save if it has none yet. Returns the folder of the game, or nothing if it
    /// uses the usual ones.
    std::optional<std::string> Open();

private:
    enum class Place {
        /// The usual folders, which the game shares with nobody.
        Usual,
        /// The folder of the game.
        Own,
        /// The game has no save yet, and no game uses the usual folders.
        NoneUsualIsFree,
        /// The game has no save yet, and another one uses the usual folders.
        NoneUsualIsTaken,
    };
    Place GetPlace() const;

    /// Returns when the save in the usual folders was last written, or nothing if there is none.
    std::optional<u64> GetUsualSaveTime() const;
    /// Writes in a file that this game uses the folder that the file is about.
    bool WriteGame(const std::string& path) const;

    u64 title_id;
    u64 extdata_id;
    std::string content_id;
    std::string game_name;
    /// The folder of all games with this title ID.
    std::string root;
    /// The folder of this game.
    std::string folder;
};

} // namespace Core
