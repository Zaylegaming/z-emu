// Copyright 2027 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "ios/app.h"
#include "ios/multiplayer.h"
#include "network/online/online.h"

using IOSFrontend::Multiplayer;
using IOSFrontend::RoomResult;

NSNotificationName const RoomChangedNotification = @"RoomChanged";

static NSString* const NICKNAME_KEY = @"nickname";

NSString* GetRoomResultText(RoomResult result) {
    switch (result) {
    case RoomResult::Success:
    case RoomResult::Cancelled:
        return nil;
    case RoomResult::RoomNotFound:
        return Localized(@"Aucun salon n'a ce code. Vérifie-le, ou demande une nouvelle "
                         @"invitation : un code ne marche plus quand l'hôte a fermé le salon.",
                         @"No room has this code. Check it, or ask for a new invitation: a code "
                         @"stops working once the host has closed the room.");
    case RoomResult::ServiceUnavailable:
        return Localized(@"Le service en ligne ne répond pas. Vérifie ta connexion internet, puis "
                         @"réessaie.",
                         @"The online service does not answer. Check your internet connection, "
                         @"then try again.");
    case RoomResult::HostUnreachable:
        return Localized(@"L'hôte ne répond pas. Demande-lui si Z Emu est toujours ouvert, puis "
                         @"réessaie.",
                         @"The host does not answer. Ask them whether Z Emu is still open, then "
                         @"try again.");
    case RoomResult::NetworkBlocked:
        return Localized(@"Ton réseau ou celui de l'hôte bloque les connexions directes entre "
                         @"joueurs. Essayez un autre réseau, par exemple le Wi-Fi de la maison à "
                         @"la place des données mobiles. Si vous êtes plus de deux, quelqu'un "
                         @"d'autre peut aussi créer le salon.",
                         @"Your network or the one of the host blocks direct connections between "
                         @"players. Try another network, for example the Wi-Fi at home instead of "
                         @"mobile data. If you are more than two, somebody else can also create "
                         @"the room.");
    case RoomResult::WrongPassword:
        return Localized(@"Ce mot de passe n'est pas le bon.", @"The password is not correct.");
    case RoomResult::WrongVersion:
        return Localized(@"Vous n'avez pas la même version de Z Emu. Mettez-la à jour tous les "
                         @"deux.",
                         @"You do not have the same version of Z Emu. Both of you should update "
                         @"it.");
    case RoomResult::RoomIsFull:
        return Localized(@"Ce salon est plein.", @"This room is full.");
    case RoomResult::TooManyRooms:
        return Localized(@"Trop de salons ont été ouverts. Réessaie plus tard.",
                         @"Too many rooms were opened. Try again later.");
    case RoomResult::Removed:
        return Localized(@"L'hôte t'a retiré du salon.", @"The host removed you from the room.");
    case RoomResult::ConnectionLost:
        return Localized(@"Tu n'es plus dans le salon : l'hôte l'a fermé, ou la connexion a été "
                         @"coupée.",
                         @"You are no longer in the room: the host closed it, or the connection "
                         @"was lost.");
    case RoomResult::Failed:
        break;
    }
    return Localized(@"La connexion au salon a échoué. Réessaie.",
                     @"Could not connect to the room. Try again.");
}

/// Name that the other players see.
static std::string GetNickname() {
    NSString* name = [NSUserDefaults.standardUserDefaults stringForKey:NICKNAME_KEY];
    return Network::MakeNickname(ToString(name ?: @""));
}

namespace {

enum class Row {
    Invite,
    JoinWithCode,
    Nickname,
    Code,
    Share,
    Player,
    Leave,
};

struct Section {
    std::vector<Row> rows;
    NSString* header;
    NSString* footer;
};

} // Anonymous namespace

@implementation MultiplayerViewController {
    std::string _code;
    void (^_onClose)(void);
    std::vector<Section> _sections;
    std::vector<IOSFrontend::Player> _players;
    UIAlertController* _progress;
    BOOL _wasShown;
}

+ (void)presentFrom:(UIViewController*)controller
               code:(const std::string&)code
            onClose:(void (^)(void))on_close {
    MultiplayerViewController* screen =
        [[MultiplayerViewController alloc] initWithStyle:UITableViewStyleInsetGrouped];
    screen->_code = code;
    screen->_onClose = on_close;
    UINavigationController* navigation =
        [[UINavigationController alloc] initWithRootViewController:screen];
    [controller presentViewController:navigation animated:YES completion:nil];
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = Localized(@"Multijoueur", @"Multiplayer");
    self.navigationItem.rightBarButtonItem =
        [[UIBarButtonItem alloc] initWithTitle:Localized(@"Fermer", @"Close")
                                         style:UIBarButtonItemStyleDone
                                        target:self
                                        action:@selector(close)];
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(update)
                                               name:RoomChangedNotification
                                             object:nil];
    [self update];
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (_wasShown) {
        return;
    }
    _wasShown = YES;
    if (!_code.empty() && !Multiplayer::GetInstance().IsInRoom()) {
        [self askForCode:ToNSString(_code)];
    }
}

- (void)viewDidDisappear:(BOOL)animated {
    [super viewDidDisappear:animated];
    // Also when it is pulled down.
    if (self.navigationController.isBeingDismissed && _onClose) {
        _onClose();
        _onClose = nil;
    }
}

- (void)close {
    [self.navigationController dismissViewControllerAnimated:YES completion:nil];
}

- (void)update {
    const auto& multiplayer = Multiplayer::GetInstance();
    if (multiplayer.IsInRoom()) {
        _players = multiplayer.GetPlayers();
        NSString* code_help =
            multiplayer.IsHost()
                ? Localized(@"Tes amis rejoignent avec ce code. Garde Z Emu ouvert pendant la "
                            @"partie : c'est ton appareil qui la fait tourner.",
                            @"Your friends join with this code. Keep Z Emu open while you play: "
                            @"your device runs the room.")
                : Localized(@"D'autres amis peuvent rejoindre avec ce code.",
                            @"More friends can join with this code.");
        NSString* players_header = [NSString
            stringWithFormat:Localized(@"Joueurs (%zu)", @"Players (%zu)"), _players.size()];
        NSString* players_help =
            Localized(@"Lancez tous le même jeu, puis choisissez dans ce jeu de jouer avec des "
                      @"amis à proximité (communication sans fil locale).",
                      @"All start the same game, then choose in this game to play with friends "
                      @"nearby (local wireless).");
        _sections = {
            {{Row::Code, Row::Share}, Localized(@"Code du salon", @"Room code"), code_help},
            {std::vector<Row>(_players.size(), Row::Player), players_header, players_help},
            {{Row::Leave}, nil, nil},
        };
    } else {
        _sections = {
            {{Row::Invite, Row::JoinWithCode},
             nil,
             Localized(@"Jouez ensemble par internet, avec un simple code. Pas besoin d'adresse "
                       @"IP.",
                       @"Play together over the internet, with a simple code. No IP address "
                       @"needed.")},
            {{Row::Nickname}, nil, nil},
        };
    }
    [self.tableView reloadData];
}

#pragma mark Table

- (NSInteger)numberOfSectionsInTableView:(UITableView*)tableView {
    return static_cast<NSInteger>(_sections.size());
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section {
    return static_cast<NSInteger>(_sections[section].rows.size());
}

- (NSString*)tableView:(UITableView*)tableView titleForHeaderInSection:(NSInteger)section {
    return _sections[section].header;
}

- (NSString*)tableView:(UITableView*)tableView titleForFooterInSection:(NSInteger)section {
    return _sections[section].footer;
}

- (UITableViewCell*)tableView:(UITableView*)tableView
        cellForRowAtIndexPath:(NSIndexPath*)indexPath {
    const Row row = _sections[indexPath.section].rows[indexPath.row];
    UITableViewCell* cell =
        [[UITableViewCell alloc] initWithStyle:row == Row::Player ? UITableViewCellStyleSubtitle
                                                                  : UITableViewCellStyleValue1
                               reuseIdentifier:nil];
    UILabel* label = cell.textLabel;
    label.numberOfLines = 0;
    const auto make_button = [cell, label](NSString* title, NSString* icon) {
        label.text = title;
        label.textColor = cell.tintColor;
        cell.imageView.image = [UIImage systemImageNamed:icon];
        cell.accessibilityTraits = UIAccessibilityTraitButton;
    };
    switch (row) {
    case Row::Invite:
        make_button(Localized(@"Inviter des amis", @"Invite Friends"), @"person.badge.plus");
        break;
    case Row::JoinWithCode:
        make_button(Localized(@"Rejoindre avec un code", @"Join with a Code"), @"number");
        break;
    case Row::Nickname:
        label.text = Localized(@"Ton nom", @"Your name");
        cell.detailTextLabel.text = ToNSString(GetNickname());
        cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
        break;
    case Row::Code:
        label.text = ToNSString(Multiplayer::GetInstance().GetCode());
        label.font = [UIFont monospacedSystemFontOfSize:34 weight:UIFontWeightBold];
        label.accessibilityIdentifier = @"code";
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
        break;
    case Row::Share:
        make_button(Localized(@"Partager l'invitation", @"Share Invitation"),
                    @"square.and.arrow.up");
        break;
    case Row::Player: {
        const auto& player = _players[indexPath.row];
        label.text = ToNSString(player.nickname);
        cell.detailTextLabel.text = player.game.empty()
                                        ? Localized(@"Aucun jeu lancé", @"No game started")
                                        : ToNSString(player.game);
        cell.detailTextLabel.textColor = UIColor.secondaryLabelColor;
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
        break;
    }
    case Row::Leave:
        label.text = Multiplayer::GetInstance().IsHost()
                         ? Localized(@"Fermer le salon", @"Close Room")
                         : Localized(@"Quitter le salon", @"Leave Room");
        label.textColor = UIColor.systemRedColor;
        cell.accessibilityTraits = UIAccessibilityTraitButton;
        break;
    }
    return cell;
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath {
    [tableView deselectRowAtIndexPath:indexPath animated:YES];
    switch (_sections[indexPath.section].rows[indexPath.row]) {
    case Row::Invite:
        [self invite];
        break;
    case Row::JoinWithCode:
        [self askForCode:nil];
        break;
    case Row::Nickname:
        [self askForNickname];
        break;
    case Row::Share:
        [self shareFrom:[tableView cellForRowAtIndexPath:indexPath]];
        break;
    case Row::Leave:
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
          Multiplayer::GetInstance().Leave();
        });
        break;
    default:
        break;
    }
}

#pragma mark Actions

- (void)showProgress:(NSString*)text
         cancellable:(BOOL)is_cancellable
          completion:(void (^)(void))completion {
    _progress = [UIAlertController alertControllerWithTitle:text
                                                    message:nil
                                             preferredStyle:UIAlertControllerStyleAlert];
    if (is_cancellable) {
        [_progress
            addAction:[UIAlertAction
                          actionWithTitle:Localized(@"Annuler", @"Cancel")
                                    style:UIAlertActionStyleCancel
                                  handler:^(UIAlertAction*) {
                                    self->_progress = nil;
                                    dispatch_async(
                                        dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                                          Multiplayer::GetInstance().Leave();
                                        });
                                  }]];
    }
    [self presentViewController:_progress animated:YES completion:completion];
}

/// Waits without blocking the interface, then gives the result.
- (void)run:(RoomResult (^)(void))action then:(void (^)(RoomResult result))on_result {
    UIAlertController* progress = _progress;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      const RoomResult result = action();
      dispatch_async(dispatch_get_main_queue(), ^{
        if (self->_progress != progress) {
            return; // Cancelled.
        }
        self->_progress = nil;
        [self dismissViewControllerAnimated:YES
                                 completion:^{
                                   on_result(result);
                                 }];
      });
    });
}

- (void)invite {
    [self showProgress:Localized(@"Préparation de l'invitation…", @"Preparing the invitation…")
           cancellable:NO
            completion:^{
              const std::string nickname = GetNickname();
              const std::string room_name = ToString([NSString
                  stringWithFormat:Localized(@"Salon de %@", @"Room of %@"), ToNSString(nickname)]);
              [self
                  run:^{
                    return Multiplayer::GetInstance().Invite(room_name, nickname);
                  }
                  then:^(RoomResult result) {
                    [self showFailure:result];
                  }];
            }];
}

- (void)showFailure:(RoomResult)result {
    [self update];
    if (NSString* text = GetRoomResultText(result)) {
        ShowMessage(self, self.title, text, nil);
    }
}

- (void)askForCode:(NSString*)code {
    UIAlertController* alert = [UIAlertController
        alertControllerWithTitle:Localized(@"Rejoindre avec un code", @"Join with a Code")
                         message:Localized(@"Tape le code donné par ton ami, ou colle "
                                           @"l'invitation.",
                                           @"Type the code that your friend gave you, or paste "
                                           @"the invitation.")
                  preferredStyle:UIAlertControllerStyleAlert];
    __weak UIAlertController* weak_alert = alert;
    UIAlertAction* join =
        [UIAlertAction actionWithTitle:Localized(@"Rejoindre", @"Join")
                                 style:UIAlertActionStyleDefault
                               handler:^(UIAlertAction*) {
                                 NSString* text = weak_alert.textFields.firstObject.text;
                                 [self join:Network::ParseRoomCode(ToString(text)) password:nil];
                               }];
    const auto update_button = [join](NSString* text) {
        join.enabled = !Network::ParseRoomCode(ToString(text ?: @"")).empty();
    };
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
      field.text = code;
      field.placeholder = @"ABC234";
      field.textAlignment = NSTextAlignmentCenter;
      field.autocapitalizationType = UITextAutocapitalizationTypeAllCharacters;
      field.autocorrectionType = UITextAutocorrectionTypeNo;
      field.spellCheckingType = UITextSpellCheckingTypeNo;
      [field addAction:[UIAction actionWithHandler:^(UIAction* action) {
               update_button(static_cast<UITextField*>(action.sender).text);
             }]
          forControlEvents:UIControlEventEditingChanged];
    }];
    [alert addAction:[UIAlertAction actionWithTitle:Localized(@"Annuler", @"Cancel")
                                              style:UIAlertActionStyleCancel
                                            handler:nil]];
    [alert addAction:join];
    alert.preferredAction = join;
    update_button(code);
    [self presentViewController:alert animated:YES completion:nil];
}

/// @param password Nothing the first time. Most rooms have none.
- (void)join:(const std::string&)code password:(NSString*)password {
    const std::string room_code = code;
    [self showProgress:Localized(@"Connexion au salon…", @"Connecting to the room…")
           cancellable:YES
            completion:^{
              const std::string nickname = GetNickname();
              const std::string room_password = ToString(password ?: @"");
              [self
                  run:^{
                    return Multiplayer::GetInstance().Join(room_code, room_password, nickname);
                  }
                  then:^(RoomResult result) {
                    if (result == RoomResult::WrongPassword) {
                        [self askForPasswordOf:room_code isRetry:password != nil];
                    } else {
                        [self showFailure:result];
                    }
                  }];
            }];
}

- (void)askForPasswordOf:(const std::string&)code isRetry:(BOOL)is_retry {
    NSString* text = is_retry ? GetRoomResultText(RoomResult::WrongPassword) : nil;
    UIAlertController* alert = [UIAlertController
        alertControllerWithTitle:Localized(@"Mot de passe du salon", @"Room Password")
                         message:text
                  preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
      field.secureTextEntry = YES;
    }];
    const std::string room_code = code;
    __weak UIAlertController* weak_alert = alert;
    [alert addAction:[UIAlertAction actionWithTitle:Localized(@"Annuler", @"Cancel")
                                              style:UIAlertActionStyleCancel
                                            handler:nil]];
    UIAlertAction* join = [UIAlertAction
        actionWithTitle:Localized(@"Rejoindre", @"Join")
                  style:UIAlertActionStyleDefault
                handler:^(UIAlertAction*) {
                  [self join:room_code password:weak_alert.textFields.firstObject.text ?: @""];
                }];
    [alert addAction:join];
    alert.preferredAction = join;
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)askForNickname {
    UIAlertController* alert = [UIAlertController
        alertControllerWithTitle:Localized(@"Ton nom", @"Your Name")
                         message:Localized(@"De 4 à 20 lettres ou chiffres, sans accents. Les "
                                           @"autres joueurs le voient.",
                                           @"4 to 20 letters or digits, without accents. The "
                                           @"other players see it.")
                  preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
      field.text = ToNSString(GetNickname());
      field.autocorrectionType = UITextAutocorrectionTypeNo;
      field.clearButtonMode = UITextFieldViewModeWhileEditing;
    }];
    __weak UIAlertController* weak_alert = alert;
    [alert addAction:[UIAlertAction actionWithTitle:Localized(@"Annuler", @"Cancel")
                                              style:UIAlertActionStyleCancel
                                            handler:nil]];
    [alert addAction:[UIAlertAction
                         actionWithTitle:@"OK"
                                   style:UIAlertActionStyleDefault
                                 handler:^(UIAlertAction*) {
                                   NSString* name = weak_alert.textFields.firstObject.text;
                                   [NSUserDefaults.standardUserDefaults setObject:name
                                                                           forKey:NICKNAME_KEY];
                                   [self update];
                                 }]];
    [self presentViewController:alert animated:YES completion:nil];
}

- (void)shareFrom:(UIView*)view {
    const std::string code = Multiplayer::GetInstance().GetCode();
    NSString* text = [NSString
        stringWithFormat:Localized(@"On joue ensemble sur Z Emu ? Dans le menu Multijoueur, "
                                   @"choisis « Rejoindre avec un code » et tape %@\n%@",
                                   @"Shall we play together on Z Emu? In the Multiplayer menu, "
                                   @"choose “Join with a Code” and type %@\n%@"),
                         ToNSString(code), ToNSString(Network::GetInvitationLink(code))];
    UIActivityViewController* sheet =
        [[UIActivityViewController alloc] initWithActivityItems:@[ text ]
                                          applicationActivities:nil];
    sheet.popoverPresentationController.sourceView = view;
    sheet.popoverPresentationController.sourceRect = view.bounds;
    [self presentViewController:sheet animated:YES completion:nil];
}

@end
