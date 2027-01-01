// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "ios/app.h"

namespace {

UIImage* MakeIcon(const std::vector<u16>& pixels) {
    constexpr std::size_t SIZE = 48;
    if (pixels.size() != SIZE * SIZE) {
        return nil;
    }
    std::vector<u8> rgba(SIZE * SIZE * 4);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        const u16 pixel = pixels[i];
        rgba[i * 4 + 0] = static_cast<u8>((pixel >> 11) * 255 / 31);
        rgba[i * 4 + 1] = static_cast<u8>(((pixel >> 5) & 63) * 255 / 63);
        rgba[i * 4 + 2] = static_cast<u8>((pixel & 31) * 255 / 31);
        rgba[i * 4 + 3] = 255;
    }
    CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(rgba.data(), SIZE, SIZE, 8, SIZE * 4, color_space,
                                                 static_cast<uint32_t>(kCGImageAlphaNoneSkipLast) |
                                                     kCGBitmapByteOrder32Big);
    CGImageRef image = CGBitmapContextCreateImage(context);
    UIImage* result = [UIImage imageWithCGImage:image];
    CGImageRelease(image);
    CGContextRelease(context);
    CGColorSpaceRelease(color_space);
    return result;
}

/// Whether the system made this copy for us, so that it can be moved or deleted.
bool IsTemporary(NSURL* url) {
    NSURL* temporary = [NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES];
    NSURL* inbox =
        [GetGamesFolder().URLByDeletingLastPathComponent URLByAppendingPathComponent:@"Inbox"
                                                                         isDirectory:YES];
    NSString* path = url.URLByResolvingSymlinksInPath.path;
    for (NSURL* folder in @[ temporary, inbox ]) {
        NSString* prefix = [folder.URLByResolvingSymlinksInPath.path stringByAppendingString:@"/"];
        if ([path hasPrefix:prefix]) {
            return true;
        }
    }
    return false;
}

/// @param save Nothing for an empty save.
NSString* GetSaveTitle(const std::optional<Core::SaveSource>& save) {
    if (!save) {
        return Localized(@"Nouvelle partie", @"New game");
    }
    NSString* title = nil;
    switch (save->type) {
    case Core::SaveSource::Type::Shared:
        title = Localized(@"Reprendre la sauvegarde existante", @"Continue with the existing save");
        break;
    case Core::SaveSource::Type::OtherGame:
        title = [NSString stringWithFormat:Localized(@"Copier la sauvegarde de l'autre jeu « %@ »",
                                                     @"Copy the save of the other game “%@”"),
                                           ToNSString(save->game_name)];
        break;
    case Core::SaveSource::Type::NextToGame:
        title = Localized(@"Copier le fichier .sav placé à côté du jeu",
                          @"Copy the .sav file next to the game");
        break;
    }
    if (save->time == 0) {
        return title;
    }
    NSDate* date = [NSDate dateWithTimeIntervalSince1970:static_cast<NSTimeInterval>(save->time)];
    NSString* time = [NSDateFormatter localizedStringFromDate:date
                                                    dateStyle:NSDateFormatterShortStyle
                                                    timeStyle:NSDateFormatterShortStyle];
    return [NSString stringWithFormat:@"%@ (%@)", title, time];
}

enum Section : NSInteger {
    InstallableSection,
    GameSection,
    NumSections,
};

} // Anonymous namespace

@interface LibraryViewController () <UIDocumentPickerDelegate>
@end

@implementation LibraryViewController {
    std::vector<IOSFrontend::GameInfo> _games;
    std::vector<std::string> _installableFiles;
    NSMutableDictionary<NSString*, UIImage*>* _icons;
    UIView* _emptyView;
    dispatch_queue_t _queue;
    BOOL _loaded;
    BOOL _isPreparing;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.title = @"Z Emu";
    self.navigationController.navigationBar.prefersLargeTitles = YES;
    _icons = [NSMutableDictionary dictionary];
    _queue = dispatch_queue_create("org.z-emu.library", DISPATCH_QUEUE_SERIAL);

    UIBarButtonItem* add =
        [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemAdd
                                                      target:self
                                                      action:@selector(chooseFiles)];
    add.accessibilityLabel = Localized(@"Ajouter un jeu", @"Add a game");
    UIBarButtonItem* multiplayer =
        [[UIBarButtonItem alloc] initWithImage:[UIImage systemImageNamed:@"person.2"]
                                         style:UIBarButtonItemStylePlain
                                        target:self
                                        action:@selector(openMultiplayer)];
    multiplayer.accessibilityLabel = Localized(@"Multijoueur", @"Multiplayer");
    self.navigationItem.rightBarButtonItems = @[ add, multiplayer ];
    UIBarButtonItem* settings =
        [[UIBarButtonItem alloc] initWithImage:[UIImage systemImageNamed:@"gearshape"]
                                         style:UIBarButtonItemStylePlain
                                        target:self
                                        action:@selector(openSettings)];
    settings.accessibilityLabel = Localized(@"Réglages", @"Settings");
    self.navigationItem.leftBarButtonItem = settings;

    self.tableView.rowHeight = 72;
    self.refreshControl = [[UIRefreshControl alloc] init];
    [self.refreshControl addTarget:self
                            action:@selector(reload)
                  forControlEvents:UIControlEventValueChanged];

    _emptyView = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 320, 320)];
    UILabel* label = [[UILabel alloc] initWithFrame:CGRectInset(_emptyView.bounds, 32, 0)];
    label.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    label.numberOfLines = 0;
    label.textAlignment = NSTextAlignmentCenter;
    label.textColor = UIColor.secondaryLabelColor;
    label.text = Localized(
        @"Aucun jeu pour l'instant.\n\nTouche + pour en ajouter un, ou copie tes jeux dans le "
        @"dossier « Z Emu › Jeux » avec l'app Fichiers.",
        @"No games yet.\n\nTap + to add one, or copy your games to the “Z Emu › Games” folder "
        @"with the Files app.");
    [_emptyView addSubview:label];

    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(reload)
                                               name:UIApplicationWillEnterForegroundNotification
                                             object:nil];
}

- (void)viewWillAppear:(BOOL)animated {
    [super viewWillAppear:animated];
    [self reload];
}

- (void)reload {
    if (IOSFrontend::Emulation::GetInstance().IsRunning()) {
        [self.refreshControl endRefreshing];
        return;
    }
    const std::string folder = ToString(GetGamesFolder().path);
    dispatch_async(_queue, ^{
      __block std::vector<IOSFrontend::GameInfo> games = IOSFrontend::ListGames(folder);
      dispatch_async(dispatch_get_main_queue(), ^{
        self->_games = std::move(games);
        self->_loaded = YES;
        [self->_icons removeAllObjects];
        for (const auto& game : self->_games) {
            self->_icons[ToNSString(game.path)] = MakeIcon(game.icon);
        }
        [self.tableView reloadData];
        [self.refreshControl endRefreshing];
        [self updateEmptyView];
        [self startGameFromArguments];
      });
    });
}

- (void)updateEmptyView {
    const BOOL is_empty = _loaded && _games.empty() && _installableFiles.empty();
    self.tableView.backgroundView = is_empty ? _emptyView : nil;
    self.tableView.separatorStyle =
        is_empty ? UITableViewCellSeparatorStyleNone : UITableViewCellSeparatorStyleSingleLine;
}

/// Starts the game given with "-game <file name>", for automatic checks.
- (void)startGameFromArguments {
    NSString* name = [NSUserDefaults.standardUserDefaults stringForKey:@"game"];
    static BOOL done = NO;
    if (done || !name) {
        return;
    }
    done = YES;
    for (const auto& game : _games) {
        if ([ToNSString(game.path).lastPathComponent isEqualToString:name]) {
            [self play:game];
            return;
        }
    }
}

- (void)play:(const IOSFrontend::GameInfo&)game {
    if (_isPreparing) {
        return;
    }
    _isPreparing = YES;
    const IOSFrontend::GameInfo copy = game;
    const std::vector<IOSFrontend::GameInfo> games = _games;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      const std::vector<Core::SaveSource> saves = IOSFrontend::GetSavesToChoose(copy, games);
      dispatch_async(dispatch_get_main_queue(), ^{
        self->_isPreparing = NO;
        if (saves.empty()) {
            [self start:copy];
        } else {
            [self askForSave:saves of:copy];
        }
      });
    });
}

- (void)askForSave:(const std::vector<Core::SaveSource>&)saves
                of:(const IOSFrontend::GameInfo&)game {
    NSString* text = [NSString
        stringWithFormat:Localized(@"Chaque jeu a sa propre sauvegarde, même si deux jeux ont le "
                                   @"même nom.\n\n« %@ » n'a pas encore la sienne. Avec quoi "
                                   @"doit-il commencer ?",
                                   @"Each game has its own save, even when two games have the "
                                   @"same name.\n\n“%@” has no save of its own yet. What should "
                                   @"it start with?"),
                         ToNSString(game.path).lastPathComponent];
    UIAlertController* sheet = [UIAlertController
        alertControllerWithTitle:Localized(@"Choisir une sauvegarde", @"Choose a Save")
                         message:text
                  preferredStyle:UIAlertControllerStyleActionSheet];
    const IOSFrontend::GameInfo copy = game;
    for (std::size_t i = 0; i <= saves.size(); ++i) {
        const auto choice = i < saves.size() ? std::make_optional(saves[i]) : std::nullopt;
        [sheet addAction:[UIAlertAction actionWithTitle:GetSaveTitle(choice)
                                                  style:UIAlertActionStyleDefault
                                                handler:^(UIAlertAction*) {
                                                  [self start:copy withSave:choice];
                                                }]];
    }
    [sheet addAction:[UIAlertAction actionWithTitle:Localized(@"Annuler", @"Cancel")
                                              style:UIAlertActionStyleCancel
                                            handler:nil]];
    // An iPad shows it next to something.
    sheet.popoverPresentationController.sourceView = self.view;
    sheet.popoverPresentationController.sourceRect =
        CGRectMake(CGRectGetMidX(self.view.bounds), CGRectGetMidY(self.view.bounds), 0, 0);
    sheet.popoverPresentationController.permittedArrowDirections = 0;
    [self presentViewController:sheet animated:YES completion:nil];
}

- (void)start:(const IOSFrontend::GameInfo&)game
     withSave:(const std::optional<Core::SaveSource>&)save {
    if (IOSFrontend::ChooseSave(game.path, save)) {
        [self start:game];
        return;
    }
    ShowMessage(self, ToNSString(game.title),
                Localized(@"La sauvegarde de ce jeu n'a pas pu être créée. Vérifie qu'il reste "
                          @"assez de place.",
                          @"The save for this game could not be created. Please check that there "
                          @"is enough space."),
                nil);
}

- (void)start:(const IOSFrontend::GameInfo&)game {
    GameViewController* controller =
        [[GameViewController alloc] initWithPath:game.path title:ToNSString(game.title)];
    controller.modalPresentationStyle = UIModalPresentationFullScreen;
    [self presentViewController:controller animated:YES completion:nil];
}

- (void)openSettings {
    SettingsViewController* settings =
        [[SettingsViewController alloc] initWithStyle:UITableViewStyleInsetGrouped];
    [self.navigationController pushViewController:settings animated:YES];
}

- (void)openMultiplayer {
    [MultiplayerViewController presentFrom:self code:"" onClose:nil];
}

#pragma mark Import

- (void)chooseFiles {
    UIDocumentPickerViewController* picker =
        [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeItem ]
                                                                    asCopy:YES];
    picker.allowsMultipleSelection = YES;
    picker.delegate = self;
    [self presentViewController:picker animated:YES completion:nil];
}

- (void)documentPicker:(UIDocumentPickerViewController*)picker
    didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    [self importFiles:urls];
}

- (void)importFiles:(NSArray<NSURL*>*)urls {
    [self importFiles:urls completion:nil];
}

- (void)importFiles:(NSArray<NSURL*>*)urls completion:(void (^)(void))on_success {
    UIAlertController* progress =
        [UIAlertController alertControllerWithTitle:Localized(@"Ajout en cours", @"Adding")
                                            message:urls.firstObject.lastPathComponent
                                     preferredStyle:UIAlertControllerStyleAlert];
    [self presentViewController:progress animated:YES completion:nil];

    NSURL* folder = GetGamesFolder();
    dispatch_async(_queue, ^{
      NSMutableArray<NSString*>* errors = [NSMutableArray array];
      for (NSURL* url in urls) {
          NSString* name = url.lastPathComponent;
          dispatch_async(dispatch_get_main_queue(), ^{
            progress.message = name;
          });
          const BOOL is_scoped = [url startAccessingSecurityScopedResource];
          NSString* error = IOSFrontend::IsInstallable(ToString(url.path))
                                ? [self install:url progress:progress]
                                : [self copy:url toFolder:folder];
          if (is_scoped) {
              [url stopAccessingSecurityScopedResource];
          }
          if (error) {
              [errors addObject:[NSString stringWithFormat:@"%@ : %@", name, error]];
          }
      }
      dispatch_async(dispatch_get_main_queue(), ^{
        [progress
            dismissViewControllerAnimated:YES
                               completion:^{
                                 if (errors.count > 0) {
                                     ShowMessage(self,
                                                 Localized(@"Ajout impossible", @"Could not add"),
                                                 [errors componentsJoinedByString:@"\n"], nil);
                                 } else if (on_success) {
                                     on_success();
                                 }
                                 [self reload];
                               }];
      });
    });
}

/// Returns an error, or nil.
- (NSString*)copy:(NSURL*)url toFolder:(NSURL*)folder {
    NSFileManager* files = NSFileManager.defaultManager;
    NSURL* destination = [folder URLByAppendingPathComponent:url.lastPathComponent];
    if ([url.URLByStandardizingPath isEqual:destination.URLByStandardizingPath]) {
        return nil;
    }
    if ([files fileExistsAtPath:destination.path]) {
        return Localized(@"un jeu du même nom est déjà là.",
                         @"there already is a game with this name.");
    }
    NSError* error = nil;
    // Moving is immediate, and does not need free space.
    const BOOL success = IsTemporary(url)
                             ? [files moveItemAtURL:url toURL:destination error:&error]
                             : [files copyItemAtURL:url toURL:destination error:&error];
    return success ? nil : error.localizedDescription;
}

/// Returns an error, or nil.
- (NSString*)install:(NSURL*)url progress:(UIAlertController*)progress {
    NSInteger last_percentage = -1;
    NSString* name = url.lastPathComponent;
    const auto result = IOSFrontend::InstallCIA(
        ToString(url.path),
        [&last_percentage, name, progress](std::size_t done, std::size_t total) {
            const NSInteger percentage =
                total == 0 ? 0 : static_cast<NSInteger>(static_cast<u64>(done) * 100 / total);
            if (percentage == last_percentage) {
                return;
            }
            last_percentage = percentage;
            dispatch_async(dispatch_get_main_queue(), ^{
              progress.message =
                  [NSString stringWithFormat:@"%@\n%ld %%", name, static_cast<long>(percentage)];
            });
        });
    if (IsTemporary(url)) {
        [NSFileManager.defaultManager removeItemAtPath:url.path error:nil];
    }
    switch (result) {
    case IOSFrontend::InstallResult::Success:
        return nil;
    case IOSFrontend::InstallResult::Encrypted:
        return Localized(@"ce fichier est chiffré.", @"this file is encrypted.");
    case IOSFrontend::InstallResult::Invalid:
        return Localized(@"ce fichier est abîmé.", @"this file is damaged.");
    case IOSFrontend::InstallResult::Failed:
        break;
    }
    return Localized(@"l'installation a échoué. Vérifie la place libre.",
                     @"the installation failed. Check the free space.");
}

#pragma mark Table

- (NSInteger)numberOfSectionsInTableView:(UITableView*)tableView {
    return NumSections;
}

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section {
    return static_cast<NSInteger>(section == InstallableSection ? _installableFiles.size()
                                                                : _games.size());
}

- (NSString*)tableView:(UITableView*)tableView titleForHeaderInSection:(NSInteger)section {
    if (_installableFiles.empty()) {
        return nil;
    }
    return section == InstallableSection ? Localized(@"À installer", @"To install")
                                         : Localized(@"Jeux", @"Games");
}

- (UITableViewCell*)tableView:(UITableView*)tableView
        cellForRowAtIndexPath:(NSIndexPath*)indexPath {
    UITableViewCell* cell = [tableView dequeueReusableCellWithIdentifier:@"game"];
    if (!cell) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle
                                      reuseIdentifier:@"game"];
        cell.imageView.layer.cornerRadius = 8;
        cell.imageView.clipsToBounds = YES;
        cell.detailTextLabel.textColor = UIColor.secondaryLabelColor;
        cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    }
    if (indexPath.section == InstallableSection) {
        cell.textLabel.text = ToNSString(_installableFiles[indexPath.row]).lastPathComponent;
        cell.detailTextLabel.text = Localized(@"Touche pour installer", @"Tap to install");
        cell.imageView.image = [UIImage systemImageNamed:@"square.and.arrow.down"];
        return cell;
    }
    const auto& game = _games[indexPath.row];
    cell.textLabel.text = ToNSString(game.title);
    cell.detailTextLabel.text = game.is_encrypted
                                    ? Localized(@"Jeu chiffré, il ne peut pas être lancé",
                                                @"Encrypted game, it cannot be started")
                                    : ToNSString(game.publisher);
    cell.imageView.image =
        _icons[ToNSString(game.path)] ?: [UIImage systemImageNamed:@"gamecontroller"];
    return cell;
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath {
    [tableView deselectRowAtIndexPath:indexPath animated:YES];
    if (indexPath.section == GameSection) {
        [self play:_games[indexPath.row]];
        return;
    }
    NSString* path = ToNSString(_installableFiles[indexPath.row]);
    [self importFiles:@[ [NSURL fileURLWithPath:path] ]
           completion:^{
             // The game is now in the emulated console, so this file only takes up space.
             [self confirmRemoval:path
                            title:Localized(@"Jeu installé. Supprimer le fichier d'installation ?",
                                            @"Game installed. Delete the installation file?")];
           }];
}

- (UISwipeActionsConfiguration*)tableView:(UITableView*)tableView
    trailingSwipeActionsConfigurationForRowAtIndexPath:(NSIndexPath*)indexPath {
    const BOOL is_game = indexPath.section == GameSection;
    if (is_game && _games[indexPath.row].is_installed) {
        return nil;
    }
    NSString* path =
        ToNSString(is_game ? _games[indexPath.row].path : _installableFiles[indexPath.row]);
    UIContextualAction* remove = [UIContextualAction
        contextualActionWithStyle:UIContextualActionStyleDestructive
                            title:Localized(@"Supprimer", @"Delete")
                          handler:^(UIContextualAction*, UIView*, void (^completion)(BOOL)) {
                            [self confirmRemoval:path
                                           title:Localized(@"Supprimer ce fichier ?",
                                                           @"Delete this file?")];
                            completion(NO);
                          }];
    return [UISwipeActionsConfiguration configurationWithActions:@[ remove ]];
}

- (void)confirmRemoval:(NSString*)path title:(NSString*)title {
    UIAlertController* alert =
        [UIAlertController alertControllerWithTitle:title
                                            message:path.lastPathComponent
                                     preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:Localized(@"Annuler", @"Cancel")
                                              style:UIAlertActionStyleCancel
                                            handler:nil]];
    [alert addAction:[UIAlertAction actionWithTitle:Localized(@"Supprimer", @"Delete")
                                              style:UIAlertActionStyleDestructive
                                            handler:^(UIAlertAction*) {
                                              [NSFileManager.defaultManager removeItemAtPath:path
                                                                                       error:nil];
                                              [self reload];
                                            }]];
    [self presentViewController:alert animated:YES completion:nil];
}

@end
