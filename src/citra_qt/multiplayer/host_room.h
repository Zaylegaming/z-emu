// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <memory>
#include <QDialog>
#include <QFutureWatcher>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QVariant>
#include "citra_qt/multiplayer/validation.h"
#include "network/room.h"

namespace Ui {
class HostRoom;
}

namespace Core {
class System;
}

class ConnectionError;
class ComboBoxProxyModel;

class ChatMessage;

class HostRoomWindow : public QDialog {
    Q_OBJECT

public:
    explicit HostRoomWindow(Core::System& system, QWidget* parent, QStandardItemModel* list);
    ~HostRoomWindow();

    /**
     * Updates the dialog with a new game list model.
     * This model should be the original model of the game list.
     */
    void UpdateGameList(QStandardItemModel* list);
    void RetranslateUi();

protected:
    void showEvent(QShowEvent* event) override;

private:
    void Host();
    void OnOnline();
    void JoinOwnRoom();
    void OnRelay();
    void UpdateOptions();

    std::unique_ptr<Ui::HostRoom> ui;
    Core::System& system;
    QFutureWatcher<Network::OnlineError> watcher;
    QFutureWatcher<bool> relay_watcher;
    bool has_relay = false;
    QStandardItemModel* game_list;
    ComboBoxProxyModel* proxy;
    Validation validation;
};

/**
 * Proxy Model for the game list combo box so we can reuse the game list model while still
 * displaying the fields slightly differently
 */
class ComboBoxProxyModel : public QSortFilterProxyModel {
    Q_OBJECT

public:
    int columnCount(const QModelIndex& idx) const override {
        return 1;
    }

    QVariant data(const QModelIndex& idx, int role) const override;

    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
};
