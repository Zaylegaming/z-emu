// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <optional>
#include <string>
#include "common/common_types.h"
#include "core/loader/loader.h"

namespace Core {
class HandheldSave;
class HandheldSession;
} // namespace Core

namespace Loader {

/// Loads a game of the Game Boy Advance or of the Nintendo DS
class AppLoader_Handheld final : public AppLoader {
public:
    AppLoader_Handheld(Core::System& system_, FileUtil::IOFile&& file, FileType filetype,
                       const std::string& filepath);
    ~AppLoader_Handheld() override;

    /**
     * Returns the type of the file
     * @param file FileUtil::IOFile open file
     * @return FileType found, or FileType::Error if this loader doesn't know it
     */
    static FileType IdentifyType(FileUtil::IOFileBase* file);

    FileType GetFileType() override {
        return filetype;
    }

    ResultStatus Load(std::shared_ptr<Kernel::Process>& process) override;

    std::unique_ptr<Core::GameSave> GetSave() override;

    /// The title ID of these games does not depend on all of their content.
    u64 GetSaveStateId() const override {
        return content_id.value_or(0);
    }

    std::unique_ptr<Core::HandheldSession> TakeHandheldSession() override;

    ResultStatus ReadIcon(std::vector<u8>& buffer, bool prefer_update_icon) override;

    ResultStatus ReadProgramId(u64& out_program_id) override;

    ResultStatus ReadTitle(std::string& title, bool prefer_update_title) override;

private:
    std::unique_ptr<Core::HandheldSave> GetHandheldSave();

    /// Returns a number that is different for each game.
    u64 GetContentId();

    FileType filetype;
    std::string filepath;
    /// The name of the file, without its folder and its extension.
    std::string name;
    std::optional<u64> program_id;
    std::optional<u64> content_id;
    std::unique_ptr<Core::HandheldSession> session;
};

} // namespace Loader
