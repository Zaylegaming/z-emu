// Copyright 2017-2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <QCoreApplication>
#include <QMessageBox>
#include <QString>

#include "citra_qt/multiplayer/message.h"

namespace NetworkMessage {
const ConnectionError ErrorManager::USERNAME_NOT_VALID(
    QT_TR_NOOP("Username is not valid. Must be 4 to 20 alphanumeric characters."));
const ConnectionError ErrorManager::ROOMNAME_NOT_VALID(
    QT_TR_NOOP("Room name is not valid. Must be 4 to 20 alphanumeric characters."));
const ConnectionError ErrorManager::USERNAME_NOT_VALID_SERVER(
    QT_TR_NOOP("Username is already in use or not valid. Please choose another."));
const ConnectionError ErrorManager::IP_ADDRESS_NOT_VALID(
    QT_TR_NOOP("IP is not a valid IPv4 address."));
const ConnectionError ErrorManager::PORT_NOT_VALID(
    QT_TR_NOOP("Port must be a number between 0 to 65535."));
const ConnectionError ErrorManager::GAME_NOT_SELECTED(QT_TR_NOOP(
    "You must choose a Preferred Application to host a room. If you do not have any applications "
    "in your Applications list yet, add an applications folder by clicking on the plus icon "
    "in the Applications list."));
const ConnectionError ErrorManager::NO_INTERNET(
    QT_TR_NOOP("Unable to find an internet connection. Check your internet settings."));
const ConnectionError ErrorManager::UNABLE_TO_CONNECT(
    QT_TR_NOOP("Unable to connect to the host. Verify that the connection settings are correct. If "
               "you still cannot connect, contact the room host and verify that the host is "
               "properly configured with the external port forwarded."));
const ConnectionError ErrorManager::ROOM_IS_FULL(
    QT_TR_NOOP("Unable to connect to the room because it is already full."));
const ConnectionError ErrorManager::COULD_NOT_CREATE_ROOM(
    QT_TR_NOOP("Creating a room failed. Please retry. Restarting Z Emu might be necessary."));
const ConnectionError ErrorManager::HOST_BANNED(
    QT_TR_NOOP("The host of the room has banned you. Speak with the host to unban you "
               "or try a different room."));
const ConnectionError ErrorManager::WRONG_VERSION(
    QT_TR_NOOP("Version mismatch! Please update to the latest version of Z Emu. If the problem "
               "persists, contact the room host and ask them to update the server."));
const ConnectionError ErrorManager::WRONG_PASSWORD(QT_TR_NOOP("Incorrect password."));
const ConnectionError ErrorManager::GENERIC_ERROR(QT_TR_NOOP(
    "An unknown error occurred. If this error continues to occur, please open an issue"));
const ConnectionError ErrorManager::LOST_CONNECTION(
    QT_TR_NOOP("Connection to room lost. Try to reconnect."));
const ConnectionError ErrorManager::HOST_KICKED(
    QT_TR_NOOP("You have been kicked by the room host."));
const ConnectionError ErrorManager::MAC_COLLISION(
    QT_TR_NOOP("MAC address is already in use. Please choose another."));
const ConnectionError ErrorManager::CONSOLE_ID_COLLISION(QT_TR_NOOP(
    "Your Console ID conflicted with someone else's in the room.\n\nPlease go to Emulation "
    "> Configure > System to regenerate your Console ID."));
const ConnectionError ErrorManager::PERMISSION_DENIED(
    QT_TR_NOOP("You do not have enough permission to perform this action."));
const ConnectionError ErrorManager::NO_SUCH_USER(QT_TR_NOOP(
    "The user you are trying to kick/ban could not be found.\nThey may have left the room."));
const ConnectionError ErrorManager::ROOM_NOT_FOUND(
    QT_TR_NOOP("This room does not exist anymore. The host may have closed it."));
const ConnectionError ErrorManager::SERVICE_UNAVAILABLE(
    QT_TR_NOOP("The online service does not answer. Check your internet connection, then try "
               "again."));
const ConnectionError ErrorManager::HOST_UNREACHABLE(
    QT_TR_NOOP("The host does not answer. They may have closed Z Emu or lost their internet "
               "connection."));
const ConnectionError ErrorManager::NETWORK_BLOCKED(
    QT_TR_NOOP("Your network or the one of the host blocks direct connections between players. Try "
               "another network, for example the Wi-Fi at home instead of mobile data. If you are "
               "more than two, somebody else can also create the room."));
const ConnectionError ErrorManager::TOO_MANY_ROOMS(
    QT_TR_NOOP("Too many rooms were opened from your connection. Please try again later."));
const ConnectionError ErrorManager::NO_RELAY(
    QT_TR_NOOP("The online service has no relay at the moment, so it cannot hide IP addresses. "
               "Uncheck \"Hide IP Addresses\" to open the room anyway."));

static bool WarnMessage(const std::string& title, const std::string& text) {
    // The translations are under the name of this namespace.
    const auto translate = [](const std::string& source) {
        return QCoreApplication::translate("NetworkMessage", source.c_str());
    };
    return QMessageBox::Ok == QMessageBox::warning(nullptr, translate(title), translate(text),
                                                   QMessageBox::Ok | QMessageBox::Cancel);
}

void ErrorManager::ShowError(const ConnectionError& e) {
    QMessageBox::critical(nullptr, tr("Error"), tr(e.GetString().c_str()));
}

void ShowError(Network::OnlineError error) {
    switch (error) {
    case Network::OnlineError::None:
        break;
    case Network::OnlineError::RoomNotCreated:
        ErrorManager::ShowError(ErrorManager::COULD_NOT_CREATE_ROOM);
        break;
    case Network::OnlineError::ServiceUnavailable:
        ErrorManager::ShowError(ErrorManager::SERVICE_UNAVAILABLE);
        break;
    case Network::OnlineError::TooManyRooms:
        ErrorManager::ShowError(ErrorManager::TOO_MANY_ROOMS);
        break;
    case Network::OnlineError::WrongVersion:
        ErrorManager::ShowError(ErrorManager::WRONG_VERSION);
        break;
    case Network::OnlineError::NoRelay:
        ErrorManager::ShowError(ErrorManager::NO_RELAY);
        break;
    }
}

bool WarnCloseRoom() {
    return WarnMessage(
        QT_TR_NOOP("Leave Room"),
        QT_TR_NOOP("You are about to close the room. Any network connections will be closed."));
}

bool WarnDisconnect() {
    return WarnMessage(
        QT_TR_NOOP("Disconnect"),
        QT_TR_NOOP("You are about to leave the room. Any network connections will be closed."));
}

} // namespace NetworkMessage
