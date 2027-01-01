// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#include <vector>
#include "common/common_types.h"
#include "core/game_save.h"
#include "handheld/handheld.h"

namespace Core {

/**
 * The save of a game of the Game Boy Advance or of the DS, which is a file with this name:
 *
 *   gba_nds_saves/<gba or nds>/<name>.<content ID>.sav
 *
 * Only the ID matters. The name comes from the file of the game when the save was created.
 */
class HandheldSave final : public GameSave {
public:
    /**
     * @param rom_path The path of the game, to look for a save next to it.
     * @param name The name of the file of the game, or nothing if it is unknown.
     * @param content_id What tells the game apart from the other ones with its name.
     */
    HandheldSave(Handheld::Console console, const std::string& rom_path, std::string name,
                 u64 content_id);

    std::vector<SaveSource> GetSources() const override;
    bool StartWith(const SaveSource& source) override;
    bool StartEmpty() override;
    std::string GetSaveFolder() const override;
    std::string GetExtDataFolder() const override;

    /// Gives the game a save if it has none yet. Returns the path of the file, which does not have
    /// to exist.
    std::string Open();

private:
    /// Returns the path of the save of the game, or nothing if it has none yet.
    std::string Find() const;

    std::string folder;
    std::string name;
    /// The end of the name of the save.
    std::string suffix;
    /// Where the game gets its save if it has none yet.
    std::string new_path;
    /// Other emulators keep their saves here.
    std::string path_next_to_game;
};

} // namespace Core
