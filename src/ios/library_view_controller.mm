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
    CGContextRef context = CGBitmapContextCreate(
        rgba.data(), SIZE, SIZE, 8, SIZE * 4, color_space,
        static_cast<uint32_t>(kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrder32Big);
    CGImageRef image = CGBitmapContextCreateImage(context);
    UIImage* result = [UIImage imageWithCGImage:image];
    CGImageRelease(image);
    CGContextRelease(context);
    CGColorSpaceRelease(color_space);
    return result;
}

bool IsInstallable(NSURL* url) {
    NSString* extension = url.pathExtension.lowercaseString;
    return [extension isEqualToString:@"cia"] || [extension isEqualToString:@"zcia"];
}

} // Anonymous namespace

@interface LibraryViewController () <UIDocumentPickerDelegate>
@end

@implementation LibraryViewController {
    std::vector<IOSFrontend::GameInfo> _games;
    NSMutableDictionary<NSString*, UIImage*>* _icons;
    UILabel* _emptyLabel;
    dispatch_queue_t _queue;
    BOOL _loaded;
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
    self.navigationItem.rightBarButtonItem = add;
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

    _emptyLabel = [[UILabel alloc] init];
    _emptyLabel.numberOfLines = 0;
    _emptyLabel.textAlignment = NSTextAlignmentCenter;
    _emptyLabel.textColor = UIColor.secondaryLabelColor;
    _emptyLabel.text = Localized(
        @"Aucun jeu pour l'instant.\n\nTouche + pour en ajouter un, ou copie tes jeux dans le "
        @"dossier « Z Emu › Jeux » avec l'app Fichiers.",
        @"No games yet.\n\nTap + to add one, or copy your games to the “Z Emu › Games” folder with "
        @"the Files app.");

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
            [self updateEmptyLabel];
            [self startGameFromArguments];
        });
    });
}

- (void)updateEmptyLabel {
    const BOOL is_empty = _loaded && _games.empty();
    self.tableView.backgroundView = is_empty ? _emptyLabel : nil;
    self.tableView.separatorStyle =
        is_empty ? UITableViewCellSeparatorStyleNone : UITableViewCellSeparatorStyleSingleLine;
}

- (void)viewWillLayoutSubviews {
    [super viewWillLayoutSubviews];
    _emptyLabel.preferredMaxLayoutWidth = self.view.bounds.size.width - 48;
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
    UIAlertController* progress = [UIAlertController
        alertControllerWithTitle:Localized(@"Ajout en cours", @"Adding")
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
            NSString* error = IsInstallable(url) ? [self install:url progress:progress]
                                                 : [self copy:url toFolder:folder];
            if (is_scoped) {
                [url stopAccessingSecurityScopedResource];
            }
            if (error) {
                [errors addObject:[NSString stringWithFormat:@"%@ : %@", name, error]];
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [progress dismissViewControllerAnimated:YES
                                         completion:^{
                                             if (errors.count > 0) {
                                                 ShowMessage(
                                                     self,
                                                     Localized(@"Ajout impossible",
                                                               @"Could not add"),
                                                     [errors componentsJoinedByString:@"\n"], nil);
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
    // The system gives a temporary copy, which can be moved without copying it again.
    const BOOL is_temporary = [url.path hasPrefix:NSTemporaryDirectory()] ||
                              [url.path containsString:@"/tmp/"] ||
                              [url.path containsString:@"/Inbox/"];
    const BOOL success = is_temporary ? [files moveItemAtURL:url toURL:destination error:&error]
                                      : [files copyItemAtURL:url toURL:destination error:&error];
    return success ? nil : error.localizedDescription;
}

/// Returns an error, or nil.
- (NSString*)install:(NSURL*)url progress:(UIAlertController*)progress {
    NSInteger last_percentage = -1;
    NSString* name = url.lastPathComponent;
    const auto result = IOSFrontend::InstallCIA(
        ToString(url.path), [&last_percentage, name, progress](std::size_t done, std::size_t total) {
            const NSInteger percentage =
                total == 0 ? 0 : static_cast<NSInteger>(static_cast<u64>(done) * 100 / total);
            if (percentage == last_percentage) {
                return;
            }
            last_percentage = percentage;
            dispatch_async(dispatch_get_main_queue(), ^{
                progress.message = [NSString stringWithFormat:@"%@\n%ld %%", name,
                                                              static_cast<long>(percentage)];
            });
        });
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

- (NSInteger)tableView:(UITableView*)tableView numberOfRowsInSection:(NSInteger)section {
    return static_cast<NSInteger>(_games.size());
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
    const auto& game = _games[indexPath.row];
    cell.textLabel.text = ToNSString(game.title);
    cell.detailTextLabel.text =
        game.is_encrypted ? Localized(@"Jeu chiffré, il ne peut pas être lancé",
                                      @"Encrypted game, it cannot be started")
                          : ToNSString(game.publisher);
    cell.imageView.image =
        _icons[ToNSString(game.path)] ?: [UIImage systemImageNamed:@"gamecontroller"];
    return cell;
}

- (void)tableView:(UITableView*)tableView didSelectRowAtIndexPath:(NSIndexPath*)indexPath {
    [tableView deselectRowAtIndexPath:indexPath animated:YES];
    [self play:_games[indexPath.row]];
}

- (UISwipeActionsConfiguration*)tableView:(UITableView*)tableView
    trailingSwipeActionsConfigurationForRowAtIndexPath:(NSIndexPath*)indexPath {
    if (_games[indexPath.row].is_installed) {
        return nil;
    }
    NSString* path = ToNSString(_games[indexPath.row].path);
    UIContextualAction* remove = [UIContextualAction
        contextualActionWithStyle:UIContextualActionStyleDestructive
                            title:Localized(@"Supprimer", @"Delete")
                          handler:^(UIContextualAction*, UIView*, void (^completion)(BOOL)) {
                              [self confirmRemoval:path];
                              completion(NO);
                          }];
    return [UISwipeActionsConfiguration configurationWithActions:@[ remove ]];
}

- (void)confirmRemoval:(NSString*)path {
    UIAlertController* alert = [UIAlertController
        alertControllerWithTitle:Localized(@"Supprimer ce fichier ?", @"Delete this file?")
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
