// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <limits>
#include <QColor>
#include <QImage>
#include <QList>
#include <QLocale>
#include <QMetaType>
#include <QTime>
#include <QtConcurrent/QtConcurrentRun>
#include "citra_qt/game_list_p.h"
#include "citra_qt/multiplayer/host_room.h"
#include "citra_qt/multiplayer/message.h"
#include "citra_qt/multiplayer/state.h"
#include "citra_qt/multiplayer/validation.h"
#include "citra_qt/uisettings.h"
#include "common/logging/log.h"
#include "core/hle/service/cfg/cfg.h"
#include "core/hle/service/fs/archive.h"
#include "network/network.h"
#include "network/online/online.h"
#include "ui_host_room.h"

/// In the same order as the choices of the window.
enum HostType { Public, CodeOnly, Local };

HostRoomWindow::HostRoomWindow(Core::System& system_, QWidget* parent, QStandardItemModel* list)
    : QDialog(parent, Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowSystemMenuHint),
      ui(std::make_unique<Ui::HostRoom>()), system{system_} {
    ui->setupUi(this);

    ui->username->setReadOnly(true);

    // set up validation for all of the fields
    ui->room_name->setValidator(validation.GetRoomName());
    ui->port->setValidator(validation.GetPort());
    ui->port->setPlaceholderText(QString::number(Network::DefaultRoomPort));

    // Create a proxy to the game list to display the list of preferred games
    game_list = new QStandardItemModel;
    UpdateGameList(list);

    proxy = new ComboBoxProxyModel;
    proxy->setSourceModel(game_list);
    proxy->sort(0, Qt::AscendingOrder);
    ui->game_list->setModel(proxy);

    // Connect all the widgets to the appropriate events
    connect(ui->host, &QPushButton::clicked, this, &HostRoomWindow::Host);
    connect(ui->host_type, &QComboBox::currentIndexChanged, this, &HostRoomWindow::UpdateOptions);
    connect(&watcher, &QFutureWatcher<Network::OnlineError>::finished, this,
            &HostRoomWindow::OnOnline);
    connect(&relay_watcher, &QFutureWatcher<bool>::finished, this, &HostRoomWindow::OnRelay);

    // Restore the settings:
    ui->room_name->setText(UISettings::values.room_name);
    ui->port->setText(UISettings::values.room_port);
    ui->max_player->setValue(UISettings::values.max_player);
    int index = UISettings::values.host_type;
    if (index < ui->host_type->count()) {
        ui->host_type->setCurrentIndex(index);
    }
    index = ui->game_list->findData(UISettings::values.game_id, GameListItemPath::ProgramIdRole);
    if (index != -1) {
        ui->game_list->setCurrentIndex(index);
    }
    ui->room_description->setText(UISettings::values.room_description);
    UpdateOptions();
}

HostRoomWindow::~HostRoomWindow() = default;

void HostRoomWindow::UpdateGameList(QStandardItemModel* list) {
    game_list->clear();
    game_list->appendRow(new GameListItemPath(QStringLiteral("%none%"), {},
                                              std::numeric_limits<u64>::max(), 0,
                                              Service::FS::MediaType::NAND, false, false));
    for (int i = 0; i < list->rowCount(); i++) {
        auto parent = list->item(i, 0);
        for (int j = 0; j < parent->rowCount(); j++) {
            game_list->appendRow(parent->child(j)->clone());
        }
    }
}

void HostRoomWindow::RetranslateUi() {
    ui->retranslateUi(this);
}

void HostRoomWindow::showEvent(QShowEvent* event) {
    ui->username->setText(
        QString::fromStdString(Network::MakeNickname(Service::CFG::GetUsername(system))));
    if (!relay_watcher.isRunning()) {
        relay_watcher.setFuture(QtConcurrent::run(Network::CanHideAddresses));
    }
    QDialog::showEvent(event);
}

void HostRoomWindow::Host() {
    QString username = ui->username->text();
    int pos = 0;
    if (validation.GetNickname()->validate(username, pos) != QValidator::State::Acceptable) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::USERNAME_NOT_VALID);
        return;
    }
    if (!ui->room_name->hasAcceptableInput()) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::ROOMNAME_NOT_VALID);
        return;
    }
    if (!ui->port->hasAcceptableInput()) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::PORT_NOT_VALID);
        return;
    }
    if (ui->game_list->currentIndex() == -1) {
        NetworkMessage::ErrorManager::ShowError(NetworkMessage::ErrorManager::GAME_NOT_SELECTED);
        return;
    }
    if (auto member = Network::GetRoomMember().lock()) {
        if (member->GetState() == Network::RoomMember::State::Joining) {
            return;
        } else if (member->IsConnected()) {
            auto parent = static_cast<MultiplayerState*>(parentWidget());
            if (!parent->OnCloseRoom()) {
                close();
                return;
            }
        }
        ui->host->setDisabled(true);

        auto game_name = ui->game_list->currentData(GameListItemPath::FullPathRole).toString();
        auto game_id = ui->game_list->currentData(GameListItemPath::ProgramIdRole).toLongLong();
        const bool is_local = ui->host_type->currentIndex() == HostType::Local;
        // Only this device can reach the port of an online room: the others use the code.
        const std::string address = is_local ? "" : "127.0.0.1";
        const auto port = !is_local                ? 0
                          : ui->port->isModified() ? ui->port->text().toInt()
                                                   : Network::DefaultRoomPort;
        auto password = ui->password->text().toStdString();
        Network::Room::BanList ban_list{};
        if (ui->load_ban_list->isChecked()) {
            ban_list = UISettings::values.ban_list;
        }
        const auto room = Network::GetRoom().lock();
        const bool created =
            room && room->Create(ui->room_name->text().toStdString(),
                                 ui->room_description->toPlainText().toStdString(), address,
                                 static_cast<u16>(port), password, ui->max_player->value(),
                                 ui->username->text().toStdString(), game_name.toStdString(),
                                 game_id, nullptr, ban_list);
        if (!created) {
            NetworkMessage::ErrorManager::ShowError(
                NetworkMessage::ErrorManager::COULD_NOT_CREATE_ROOM);
            LOG_ERROR(Network, "Could not create room!");
            ui->host->setEnabled(true);
            return;
        }

        // Store settings
        UISettings::values.room_name = ui->room_name->text();
        UISettings::values.game_id =
            ui->game_list->currentData(GameListItemPath::ProgramIdRole).toLongLong();
        UISettings::values.max_player = ui->max_player->value();

        UISettings::values.host_type = ui->host_type->currentIndex();
        UISettings::values.room_port = (ui->port->isModified() && !ui->port->text().isEmpty())
                                           ? ui->port->text()
                                           : QString::number(Network::DefaultRoomPort);
        UISettings::values.room_description = ui->room_description->toPlainText();

        if (is_local) {
            JoinOwnRoom();
            return;
        }
        ui->host->setText(tr("Opening..."));
        watcher.setFuture(
            QtConcurrent::run([room, is_listed = ui->host_type->currentIndex() == HostType::Public,
                               hide_addresses = ui->hide_addresses->isChecked()] {
                return room->GoOnline(is_listed, hide_addresses);
            }));
    }
}

void HostRoomWindow::OnOnline() {
    ui->host->setText(tr("Host Room"));
    const Network::OnlineError error = watcher.result();
    if (error == Network::OnlineError::None) {
        JoinOwnRoom();
        return;
    }
    ui->host->setEnabled(true);
    if (auto room = Network::GetRoom().lock()) {
        room->Destroy();
    }
    NetworkMessage::ShowError(error);
}

void HostRoomWindow::JoinOwnRoom() {
    ui->host->setEnabled(true);
    const auto room = Network::GetRoom().lock();
    const auto member = Network::GetRoomMember().lock();
    if (room && member) {
        member->Join(ui->username->text().toStdString(), Service::CFG::GetConsoleIdHash(system),
                     "127.0.0.1", room->GetRoomInformation().port, 0,
                     Service::CFG::GetConsoleMacAddress(system),
                     ui->password->text().toStdString());
    }
    close();
}

void HostRoomWindow::OnRelay() {
    if (has_relay != relay_watcher.result()) {
        has_relay = !has_relay;
        UpdateOptions();
    }
}

void HostRoomWindow::UpdateOptions() {
    const int host_type = ui->host_type->currentIndex();
    ui->port->setEnabled(host_type == HostType::Local);
    // Only a relay can hide the addresses. Strangers can join public rooms.
    ui->hide_addresses->setVisible(has_relay);
    ui->hide_addresses->setEnabled(host_type != HostType::Local);
    ui->hide_addresses->setChecked(has_relay && host_type == HostType::Public);
    ui->address_notice->setVisible(!has_relay && host_type == HostType::Public);
}

QVariant ComboBoxProxyModel::data(const QModelIndex& idx, int role) const {
    std::string full_path;
    // Special case for No Preference
    if (role == GameListItemPath::FullPathRole) {
        full_path = QSortFilterProxyModel::data(idx, GameListItemPath::FullPathRole)
                        .toString()
                        .toStdString();
        if (full_path == "%none%") {
            return QString::fromStdString("%none%");
        }
        // Else fallthrough using DisplayRole
        role = Qt::DisplayRole;
    }
    if (role != Qt::DisplayRole) {
        auto val = QSortFilterProxyModel::data(idx, role);
        // If its the icon, shrink it to 16x16
        if (role == Qt::DecorationRole)
            val = val.value<QImage>().scaled(16, 16, Qt::KeepAspectRatio);
        return val;
    }
    full_path =
        QSortFilterProxyModel::data(idx, GameListItemPath::FullPathRole).toString().toStdString();
    if (full_path == "%none%") {
        return tr("No Preference");
    } else {
        std::string filename;
        Common::SplitPath(full_path, nullptr, &filename, nullptr);
        QString title = QSortFilterProxyModel::data(idx, GameListItemPath::TitleRole).toString();
        return title.isEmpty() ? QString::fromStdString(filename) : title;
    }
}

bool ComboBoxProxyModel::lessThan(const QModelIndex& left, const QModelIndex& right) const {
    auto leftData = left.data(GameListItemPath::TitleRole).toString();
    auto rightData = right.data(GameListItemPath::TitleRole).toString();
    return leftData.compare(rightData) < 0;
}
