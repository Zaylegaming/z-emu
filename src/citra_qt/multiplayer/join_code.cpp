// Copyright 2027 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include "citra_qt/multiplayer/join_code.h"
#include "citra_qt/multiplayer/state.h"
#include "core/hle/service/cfg/cfg.h"
#include "network/network.h"
#include "network/online/online.h"

JoinCodeWindow::JoinCodeWindow(Core::System& system_, QWidget* parent)
    : QDialog(parent, Qt::WindowTitleHint | Qt::WindowCloseButtonHint | Qt::WindowSystemMenuHint),
      system{system_} {
    auto* layout = new QVBoxLayout(this);
    explanation = new QLabel(this);
    explanation->setWordWrap(true);
    layout->addWidget(explanation);

    code = new QLineEdit(this);
    QFont font = code->font();
    font.setPointSizeF(font.pointSizeF() * 1.8);
    code->setFont(font);
    code->setAlignment(Qt::AlignCenter);
    code->setPlaceholderText(QStringLiteral("ABC234"));
    layout->addWidget(code);

    password_label = new QLabel(this);
    password_label->setVisible(false);
    layout->addWidget(password_label);
    password = new QLineEdit(this);
    password->setEchoMode(QLineEdit::PasswordEchoOnEdit);
    password->setVisible(false);
    layout->addWidget(password);

    status = new QLabel(this);
    status->setWordWrap(true);
    layout->addWidget(status);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    cancel = new QPushButton(this);
    cancel->setAutoDefault(false);
    buttons->addWidget(cancel);
    join = new QPushButton(this);
    join->setDefault(true);
    buttons->addWidget(join);
    layout->addLayout(buttons);

    connect(code, &QLineEdit::textChanged, this, &JoinCodeWindow::UpdateWidgets);
    connect(join, &QPushButton::clicked, this, &JoinCodeWindow::Join);
    connect(cancel, &QPushButton::clicked, this, &JoinCodeWindow::reject);
    connect(&watcher, &QFutureWatcher<void>::finished, this, &JoinCodeWindow::OnFinished);

    setMinimumWidth(380);
    RetranslateUi();
}

JoinCodeWindow::~JoinCodeWindow() = default;

void JoinCodeWindow::RetranslateUi() {
    setWindowTitle(tr("Join with a Code"));
    explanation->setText(tr("Type the code that your friend gave you, or paste the invitation."));
    password_label->setText(tr("This room has a password:"));
    cancel->setText(tr("Cancel"));
    UpdateWidgets();
}

void JoinCodeWindow::showEvent(QShowEvent* event) {
    if (!watcher.isRunning()) {
        // Most of the time, people have just copied the invitation.
        const QString copied = QApplication::clipboard()->text().left(1000);
        const QString found = QString::fromStdString(Network::ParseRoomCode(copied.toStdString()));
        const bool is_invitation =
            !found.isEmpty() && (copied.contains(QLatin1Char('/')) || copied.trimmed() == found);
        code->setText(is_invitation ? found : QString{});
        password->clear();
        password->setVisible(false);
        password_label->setVisible(false);
        status->clear();
        status->setVisible(false);
        code->setFocus();
        adjustSize();
    }
    QDialog::showEvent(event);
}

void JoinCodeWindow::UpdateWidgets() {
    const bool is_joining = watcher.isRunning();
    code->setEnabled(!is_joining);
    password->setEnabled(!is_joining);
    join->setEnabled(!is_joining && !Network::ParseRoomCode(code->text().toStdString()).empty());
    join->setText(is_joining ? tr("Connecting...") : tr("Join"));
}

void JoinCodeWindow::Join() {
    const auto member = Network::GetRoomMember().lock();
    if (!member || watcher.isRunning() ||
        member->GetState() == Network::RoomMember::State::Joining) {
        return;
    }
    if (member->IsConnected() && !static_cast<MultiplayerState*>(parentWidget())->OnCloseRoom()) {
        return;
    }

    status->setVisible(false);
    watcher.setFuture(QtConcurrent::run(
        [member, nickname = Network::MakeNickname(Service::CFG::GetUsername(system)),
         console_id = Service::CFG::GetConsoleIdHash(system),
         address =
             Network::GetOnlineRoomAddress(Network::ParseRoomCode(code->text().toStdString())),
         mac_address = Service::CFG::GetConsoleMacAddress(system),
         password = password->text().toStdString()] {
            member->Join(nickname, console_id, address.c_str(), 0, 0, mac_address, password);
        }));
    UpdateWidgets();
}

void JoinCodeWindow::OnFinished() {
    UpdateWidgets();
    const auto member = Network::GetRoomMember().lock();
    if (member && member->IsConnected()) {
        hide();
    } else if (password->isVisible()) {
        // It could not be selected as long as it was disabled.
        password->setFocus();
        password->selectAll();
    }
}

bool JoinCodeWindow::HandleError(const Network::RoomMember::Error& error) {
    if (!isVisible()) {
        return false;
    }
    switch (error) {
    case Network::RoomMember::Error::WrongPassword:
        // The first time, the player could not know.
        status->setText(password->isVisible() ? tr("The password is not correct.") : QString{});
        password_label->setVisible(true);
        password->setVisible(true);
        password->setFocus();
        break;
    case Network::RoomMember::Error::RoomNotFound:
        status->setText(tr("No room has this code. Check it, or ask for a new invitation: a code "
                           "stops working once the host has closed the room."));
        break;
    case Network::RoomMember::Error::ServiceUnavailable:
        status->setText(tr("The online service does not answer. Check your internet connection, "
                           "then try again."));
        break;
    case Network::RoomMember::Error::HostUnreachable:
    case Network::RoomMember::Error::CouldNotConnect:
        status->setText(tr("The host does not answer. Ask them whether Z Emu is still open, then "
                           "try again."));
        break;
    case Network::RoomMember::Error::NetworkBlocked:
        status->setText(tr("Your network or the one of the host blocks direct connections between "
                           "players. Try another network, for example the Wi-Fi at home instead of "
                           "mobile data. If you are more than two, somebody else can also create "
                           "the room."));
        break;
    default:
        return false;
    }
    status->setVisible(!status->text().isEmpty());
    UpdateWidgets();
    adjustSize();
    return true;
}

void JoinCodeWindow::reject() {
    if (watcher.isRunning()) {
        // Stops looking for the host.
        if (const auto member = Network::GetRoomMember().lock()) {
            member->Leave();
        }
    }
    QDialog::reject();
}
