// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <vector>
#include <QDialog>
#include "core/game_save.h"

class QButtonGroup;

/// Asks which save a game should start with, see Core::GameSave::GetSources.
class SaveDialog final : public QDialog {
    Q_OBJECT

public:
    /// @param game_name The name of the file of the game.
    explicit SaveDialog(QWidget* parent, const QString& game_name,
                        std::vector<Core::SaveSource> sources);
    ~SaveDialog() override;

    /// Returns the save that the user chose, or nothing for an empty one.
    std::optional<Core::SaveSource> GetSource() const;

private:
    std::vector<Core::SaveSource> sources;
    QButtonGroup* choices;
};
