// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include "network/room_member.h"

class QLabel;
class QLineEdit;
class QPushButton;

namespace Core {
class System;
}

/// Asks for the code of an invitation, and joins the room.
class JoinCodeWindow : public QDialog {
    Q_OBJECT

public:
    /// The parent must be the MultiplayerState.
    explicit JoinCodeWindow(Core::System& system, QWidget* parent);
    ~JoinCodeWindow() override;

    void RetranslateUi();

    /// Returns whether the error was about this window, which then shows it.
    bool HandleError(const Network::RoomMember::Error& error);

    void reject() override;

protected:
    void showEvent(QShowEvent* event) override;

private:
    void Join();
    void OnFinished();
    void UpdateWidgets();

    Core::System& system;
    QFutureWatcher<void> watcher;

    QLabel* explanation;
    QLineEdit* code;
    QLabel* password_label;
    QLineEdit* password;
    QLabel* status;
    QPushButton* join;
    QPushButton* cancel;
};
