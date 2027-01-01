// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CATransaction.h>
#include "ios/app.h"

namespace {

using ResultStatus = Core::System::ResultStatus;

/// Height of both screens at full width, divided by their width.
constexpr CGFloat PORTRAIT_RATIO = 1.35;

NSString* GetStopText(ResultStatus status) {
    switch (status) {
    case ResultStatus::ErrorGetLoader:
    case ResultStatus::ErrorLoader_ErrorInvalidFormat:
        return Localized(@"Ce fichier n'est pas un jeu 3DS, ou il est abîmé.",
                         @"This file is not a 3DS game, or it is damaged.");
    case ResultStatus::ErrorLoader_ErrorEncrypted:
        return Localized(
            @"Ce jeu est chiffré. Il faut une copie déchiffrée, faite avec ta console.",
            @"This game is encrypted. Use a decrypted copy, made with your console.");
    case ResultStatus::ErrorLoader_ErrorGbaTitle:
        return Localized(@"Les jeux Game Boy Advance de la console virtuelle ne marchent pas.",
                         @"Game Boy Advance titles from the Virtual Console do not work.");
    case ResultStatus::ErrorLoader_ErrorPatches:
    case ResultStatus::ErrorLoader_ErrorPatchesInvalidTitle:
        return Localized(@"Un patch de ce jeu ne marche pas.", @"A patch for this game fails.");
    case ResultStatus::ErrorSystemFiles:
        return Localized(@"Ce jeu a besoin de fichiers système de la console qui manquent.",
                         @"This game needs system files from the console that are missing.");
    case ResultStatus::ErrorN3DSApplication:
        return Localized(@"Ce jeu demande le mode New 3DS. Active-le dans les réglages.",
                         @"This game needs New 3DS mode. Turn it on in the settings.");
    case ResultStatus::ErrorCoreExceptionRaised:
        return Localized(@"Le jeu a planté.", @"The game crashed.");
    default:
        return Localized(@"Le jeu s'est arrêté à cause d'une erreur.",
                         @"The game stopped because of an error.");
    }
}

} // Anonymous namespace

/// Shows the picture of the game. The Metal layer is not the own layer of the view, because the
/// thread of the emulation changes it, which UIKit does not allow for layers of views.
@interface MetalView : UIView
@property(nonatomic, readonly) CAMetalLayer* metalLayer;
- (void)setFrame:(CGRect)frame scale:(CGFloat)scale;
@end

@implementation MetalView

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        _metalLayer = [CAMetalLayer layer];
        _metalLayer.backgroundColor = UIColor.blackColor.CGColor;
        [self.layer addSublayer:_metalLayer];
    }
    return self;
}

- (void)setFrame:(CGRect)frame scale:(CGFloat)scale {
    self.frame = frame;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _metalLayer.frame = self.bounds;
    _metalLayer.contentsScale = scale;
    [CATransaction commit];
}

@end

@interface GameViewController () <ControlsViewDelegate>
@end

@implementation GameViewController {
    std::string _path;
    NSString* _gameTitle;
    MetalView* _screen;
    ControlsView* _controls;
    UIButton* _menuButton;
    UILabel* _statusLabel;
    UILabel* _speedLabel;
    UIActivityIndicatorView* _spinner;
    NSString* _lastText;
    CGSize _pixelSize;
    CGFloat _scale;
    BOOL _wasShown;
    BOOL _wasStarted;
    BOOL _isMenuOpen;
    BOOL _isInBackground;
    BOOL _isClosing;
}

- (instancetype)initWithPath:(const std::string&)path title:(NSString*)title {
    self = [super initWithNibName:nil bundle:nil];
    if (self) {
        _path = path;
        _gameTitle = title;
    }
    return self;
}

- (BOOL)prefersStatusBarHidden {
    return YES;
}

- (BOOL)prefersHomeIndicatorAutoHidden {
    return NO;
}

- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures {
    // The buttons are near the edges. Ask for a second swipe before leaving the game.
    return UIRectEdgeAll;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;

    _screen = [[MetalView alloc] init];
    _screen.backgroundColor = UIColor.blackColor;
    [self.view addSubview:_screen];

    _statusLabel = [[UILabel alloc] init];
    _statusLabel.textColor = UIColor.whiteColor;
    _statusLabel.textAlignment = NSTextAlignmentCenter;
    _statusLabel.numberOfLines = 0;
    _statusLabel.text =
        [NSString stringWithFormat:Localized(@"Chargement de %@", @"Loading %@"), _gameTitle];
    [self.view addSubview:_statusLabel];
    _spinner = [[UIActivityIndicatorView alloc]
        initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleLarge];
    _spinner.color = UIColor.whiteColor;
    [_spinner startAnimating];
    [self.view addSubview:_spinner];

    _controls = [[ControlsView alloc] initWithFrame:self.view.bounds];
    _controls.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _controls.delegate = self;
    __weak GameViewController* weak_self = self;
    _controls.onButtonsHiddenChange = ^{
      [weak_self.view setNeedsLayout];
    };
    [self.view addSubview:_controls];

    _speedLabel = [[UILabel alloc] init];
    _speedLabel.textColor = UIColor.whiteColor;
    _speedLabel.backgroundColor = [UIColor colorWithWhite:0 alpha:0.5];
    _speedLabel.font = [UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightRegular];
    _speedLabel.hidden = ![NSUserDefaults.standardUserDefaults boolForKey:@"showSpeed"];
    [self.view addSubview:_speedLabel];

    _menuButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [_menuButton setImage:[UIImage systemImageNamed:@"line.3.horizontal"]
                 forState:UIControlStateNormal];
    _menuButton.tintColor = [UIColor colorWithWhite:1 alpha:0.9];
    _menuButton.backgroundColor = [UIColor colorWithWhite:0.25 alpha:0.45];
    _menuButton.accessibilityLabel = Localized(@"Menu", @"Menu");
    [_menuButton addTarget:self
                    action:@selector(openMenu)
          forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:_menuButton];

    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    [center addObserver:self
               selector:@selector(appWillResignActive)
                   name:UIApplicationWillResignActiveNotification
                 object:nil];
    [center addObserver:self
               selector:@selector(appDidBecomeActive)
                   name:UIApplicationDidBecomeActiveNotification
                 object:nil];
    [center addObserver:self
               selector:@selector(roomChanged)
                   name:RoomChangedNotification
                 object:nil];
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    _wasShown = YES;
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    [self startIfReady];
}

- (void)viewDidDisappear:(BOOL)animated {
    [super viewDidDisappear:animated];
    UIApplication.sharedApplication.idleTimerDisabled = NO;
}

#pragma mark Layout

- (BOOL)isPortrait {
    return self.view.bounds.size.height > self.view.bounds.size.width;
}

- (CGRect)screenFrame {
    const CGRect area = UIEdgeInsetsInsetRect(self.view.bounds, self.view.safeAreaInsets);
    if (![self isPortrait]) {
        return area;
    }
    // Leave room for the buttons, even if the picture has to be smaller.
    CGFloat height = area.size.height;
    if (!_controls.buttonsHidden) {
        height -= [ControlsView portraitHeightForWidth:area.size.width];
    }
    const CGFloat width = std::min(area.size.width, height / PORTRAIT_RATIO);
    return CGRectMake(CGRectGetMidX(area) - width / 2, CGRectGetMinY(area), width,
                      width * PORTRAIT_RATIO);
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    const CGRect frame = CGRectIntegral([self screenFrame]);
    if (frame.size.width < 1 || frame.size.height < 1) {
        return;
    }
    _scale = self.view.window.screen.nativeScale ?: UIScreen.mainScreen.nativeScale;
    [_screen setFrame:frame scale:_scale];

    const CGPoint center = CGPointMake(CGRectGetMidX(frame), CGRectGetMidY(frame));
    _spinner.center = CGPointMake(center.x, center.y - 40);
    const CGFloat label_width = frame.size.width - 40;
    const CGFloat label_height =
        [_statusLabel sizeThatFits:CGSizeMake(label_width, CGFLOAT_MAX)].height;
    _statusLabel.frame =
        CGRectMake(center.x - label_width / 2, center.y, label_width, label_height);
    _speedLabel.frame = CGRectMake(frame.origin.x, frame.origin.y, 130, 16);

    constexpr CGFloat MENU_SIZE = 40;
    _menuButton.bounds = CGRectMake(0, 0, MENU_SIZE, MENU_SIZE);
    _menuButton.layer.cornerRadius = MENU_SIZE / 2;
    _menuButton.center = [self isPortrait]
                             ? _controls.portraitMenuCenter
                             : CGPointMake(center.x, frame.origin.y + MENU_SIZE / 2 + 6);

    const CGSize size =
        CGSizeMake(std::round(frame.size.width * _scale), std::round(frame.size.height * _scale));
    if (CGSizeEqualToSize(size, _pixelSize)) {
        return;
    }
    _pixelSize = size;
    if (_wasStarted) {
        IOSFrontend::Emulation::GetInstance().Resize(
            static_cast<u32>(size.width), static_cast<u32>(size.height), [self isPortrait]);
    } else {
        [self startIfReady];
    }
}

- (void)viewSafeAreaInsetsDidChange {
    [super viewSafeAreaInsetsDidChange];
    [self.view setNeedsLayout];
}

#pragma mark Emulation

- (void)startIfReady {
    if (_wasStarted || !_wasShown || _pixelSize.width < 1) {
        return;
    }
    _wasStarted = YES;

    Frontend::EmuWindow::WindowSystemInfo info;
    info.type = Frontend::WindowSystemType::MacOS;
    info.render_surface = (__bridge void*)_screen.metalLayer;
    info.render_surface_scale = static_cast<float>(_scale);

    // The callbacks run on the emulation thread.
    __weak GameViewController* weak_self = self;
    const auto on_main_thread = [](void (^block)(void)) {
        dispatch_async(dispatch_get_main_queue(), block);
    };
    IOSFrontend::Callbacks callbacks;
    callbacks.on_started = [=] {
        on_main_thread(^{
          [weak_self gameStarted];
        });
    };
    callbacks.on_progress = [=](std::size_t done, std::size_t total) {
        on_main_thread(^{
          [weak_self showProgress:done of:total];
        });
    };
    callbacks.on_stopped = [=](ResultStatus status, std::string details) {
        NSString* text = ToNSString(details);
        on_main_thread(^{
          [weak_self gameStopped:status details:text];
        });
    };
    callbacks.on_state_error = [=](ResultStatus status) {
        on_main_thread(^{
          [weak_self stateFailed:status];
        });
    };
    callbacks.on_text_requested = [=](IOSFrontend::TextRequest request) {
        on_main_thread(^{
          [weak_self askForText:request];
        });
    };
    if (!_speedLabel.hidden) {
        callbacks.on_speed = [=](double fps, double speed) {
            on_main_thread(^{
              [weak_self showSpeed:speed fps:fps];
            });
        };
    }
    IOSFrontend::Emulation::GetInstance().Start(
        _path, info, static_cast<u32>(_pixelSize.width), static_cast<u32>(_pixelSize.height),
        [self isPortrait], LoadOptions(), std::move(callbacks));
}

- (void)gameStarted {
    _statusLabel.hidden = YES;
    [_spinner stopAnimating];
}

- (void)showProgress:(std::size_t)done of:(std::size_t)total {
    if (total == 0) {
        return;
    }
    _statusLabel.text = [NSString stringWithFormat:Localized(@"Préparation des effets\n%zu sur %zu",
                                                             @"Preparing effects\n%zu of %zu"),
                                                   done, total];
    [self.view setNeedsLayout];
}

- (void)showSpeed:(double)speed fps:(double)fps {
    _speedLabel.text = [NSString stringWithFormat:@" %.0f %%   %.0f fps", speed * 100, fps];
}

- (void)gameStopped:(ResultStatus)status details:(NSString*)details {
    if (status == ResultStatus::ShutdownRequested) {
        [self close];
        return;
    }
    [_spinner stopAnimating];
    NSString* text = GetStopText(status);
    if (details.length > 0) {
        text = [NSString stringWithFormat:@"%@\n\n%@", text, details];
    }
    [self showAlert:^{
      ShowMessage(self, self->_gameTitle, text, ^{
        [self close];
      });
    }];
}

- (void)stateFailed:(ResultStatus)status {
    NSString* text = status == ResultStatus::ErrorSavestateBuildMismatch
                         ? Localized(@"Cette sauvegarde rapide vient d'une autre version de Z Emu.",
                                     @"This save state comes from another version of Z Emu.")
                         : Localized(@"La sauvegarde rapide a échoué.", @"The save state failed.");
    [self showAlert:^{
      ShowMessage(self, self->_gameTitle, text, nil);
    }];
}

- (void)askForText:(const IOSFrontend::TextRequest&)request {
    const IOSFrontend::TextRequest copy = request;
    NSString* previous_text =
        copy.refusal == Frontend::ValidationError::None && copy.message.empty() ? nil : _lastText;
    [self showAlert:^{
      AskForText(self, copy, previous_text, ^(NSString* text) {
        self->_lastText = text;
      });
    }];
}

/// Closes the menu first, because only one of them can show.
- (void)showAlert:(void (^)(void))show {
    if (_isClosing) {
        return;
    }
    if (self.presentedViewController) {
        [self dismissViewControllerAnimated:NO
                                 completion:^{
                                   [self closeMenu];
                                   show();
                                 }];
    } else {
        show();
    }
}

- (void)close {
    if (_isClosing) {
        return;
    }
    _isClosing = YES;
    // The emulation thread may need this one while it stops, so do not wait here.
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      IOSFrontend::Emulation::GetInstance().Stop();
      dispatch_async(dispatch_get_main_queue(), ^{
        [self.presentingViewController dismissViewControllerAnimated:YES completion:nil];
      });
    });
}

- (void)updatePause {
    // A pause would cut the connection with the other players.
    const bool is_menu_pausing = _isMenuOpen && !IOSFrontend::Multiplayer::GetInstance().IsInRoom();
    IOSFrontend::Emulation::GetInstance().SetPaused(is_menu_pausing || _isInBackground);
}

- (void)roomChanged {
    if (_isMenuOpen) {
        [self updatePause];
    }
}

- (void)appWillResignActive {
    // The system closes apps that draw in the background.
    _isInBackground = YES;
    [self updatePause];
}

- (void)appDidBecomeActive {
    _isInBackground = NO;
    // A phone call turns the sound off.
    [AVAudioSession.sharedInstance setActive:YES error:nil];
    [self updatePause];
}

#pragma mark Menu

- (UIAlertController*)makeSheetWithTitle:(NSString*)title {
    UIAlertController* sheet =
        [UIAlertController alertControllerWithTitle:title
                                            message:nil
                                     preferredStyle:UIAlertControllerStyleActionSheet];
    sheet.popoverPresentationController.sourceView = _menuButton;
    sheet.popoverPresentationController.sourceRect = _menuButton.bounds;
    [sheet addAction:[UIAlertAction actionWithTitle:Localized(@"Reprendre", @"Resume")
                                              style:UIAlertActionStyleCancel
                                            handler:^(UIAlertAction*) {
                                              [self closeMenu];
                                            }]];
    return sheet;
}

- (void)closeMenu {
    _isMenuOpen = NO;
    [self updatePause];
}

- (void)openMenu {
    if (self.presentedViewController || _isClosing) {
        return;
    }
    _isMenuOpen = YES;
    [self updatePause];

    UIAlertController* menu = [self makeSheetWithTitle:_gameTitle];
    const auto add = [menu](NSString* title, UIAlertActionStyle style, void (^action)(void)) {
        [menu addAction:[UIAlertAction actionWithTitle:title
                                                 style:style
                                               handler:^(UIAlertAction*) {
                                                 action();
                                               }]];
    };
    if (_statusLabel.hidden) {
        add(Localized(@"Sauvegarde rapide", @"Save state"), UIAlertActionStyleDefault, ^{
          [self openStateMenuForSaving:YES];
        });
        add(Localized(@"Charger une sauvegarde rapide", @"Load state"), UIAlertActionStyleDefault,
            ^{
              [self openStateMenuForSaving:NO];
            });
        add(Localized(@"Inverser les écrans", @"Swap screens"), UIAlertActionStyleDefault, ^{
          IOSFrontend::Emulation::GetInstance().SwapScreens();
          [self closeMenu];
        });
        if (![self isPortrait]) {
            add(Localized(@"Disposition des écrans", @"Screen layout"), UIAlertActionStyleDefault,
                ^{
                  [self openLayoutMenu];
                });
        }
        add(Localized(@"Vitesse", @"Speed"), UIAlertActionStyleDefault, ^{
          [self openSpeedMenu];
        });
    }
    add(Localized(@"Multijoueur", @"Multiplayer"), UIAlertActionStyleDefault, ^{
      [self openMultiplayerWithCode:""];
    });
    add(Localized(@"Quitter le jeu", @"Quit the game"), UIAlertActionStyleDestructive, ^{
      [self close];
    });
    [self presentViewController:menu animated:YES completion:nil];
}

- (void)openMultiplayerWithCode:(const std::string&)code {
    const std::string room_code = code;
    [self showAlert:^{
      self->_isMenuOpen = YES;
      [self updatePause];
      [MultiplayerViewController presentFrom:self
                                        code:room_code
                                     onClose:^{
                                       [self closeMenu];
                                     }];
    }];
}

- (void)showRoomMessage:(NSString*)message {
    [self showAlert:^{
      ShowMessage(self, Localized(@"Multijoueur", @"Multiplayer"), message, nil);
    }];
}

- (void)openStateMenuForSaving:(BOOL)is_saving {
    UIAlertController* sheet =
        [self makeSheetWithTitle:is_saving ? Localized(@"Sauvegarder où ?", @"Save where?")
                                           : Localized(@"Charger laquelle ?", @"Load which one?")];
    NSDateFormatter* formatter = [[NSDateFormatter alloc] init];
    formatter.dateStyle = NSDateFormatterShortStyle;
    formatter.timeStyle = NSDateFormatterShortStyle;

    const auto times = IOSFrontend::Emulation::GetInstance().GetSaveStateTimes();
    constexpr u32 NUM_SLOTS = 5;
    for (u32 slot = 1; slot <= NUM_SLOTS && slot < times.size(); ++slot) {
        const u64 time = times[slot];
        NSString* date =
            time == 0
                ? Localized(@"vide", @"empty")
                : [formatter
                      stringFromDate:[NSDate
                                         dateWithTimeIntervalSince1970:static_cast<NSTimeInterval>(
                                                                           time)]];
        UIAlertAction* action =
            [UIAlertAction actionWithTitle:[NSString stringWithFormat:@"%u : %@", slot, date]
                                     style:UIAlertActionStyleDefault
                                   handler:^(UIAlertAction*) {
                                     auto& emulation = IOSFrontend::Emulation::GetInstance();
                                     if (is_saving) {
                                         emulation.SaveState(slot);
                                     } else {
                                         emulation.LoadState(slot);
                                     }
                                     [self closeMenu];
                                   }];
        action.enabled = is_saving || time != 0;
        [sheet addAction:action];
    }
    [self presentViewController:sheet animated:YES completion:nil];
}

- (void)openLayoutMenu {
    using Settings::LayoutOption;
    UIAlertController* sheet =
        [self makeSheetWithTitle:Localized(@"Disposition des écrans", @"Screen layout")];
    const std::pair<NSString*, LayoutOption> layouts[] = {
        {Localized(@"Grand et petit", @"Large and small"), LayoutOption::LargeScreen},
        {Localized(@"Côte à côte", @"Side by side"), LayoutOption::SideScreen},
        {Localized(@"L'un sur l'autre", @"One above the other"), LayoutOption::Default},
        {Localized(@"Un seul", @"Only one"), LayoutOption::SingleScreen},
    };
    for (const auto& [title, layout] : layouts) {
        const LayoutOption value = layout;
        [sheet
            addAction:[UIAlertAction
                          actionWithTitle:title
                                    style:UIAlertActionStyleDefault
                                  handler:^(UIAlertAction*) {
                                    IOSFrontend::Emulation::GetInstance().SetLandscapeLayout(value);
                                    [NSUserDefaults.standardUserDefaults
                                        setInteger:static_cast<NSInteger>(value)
                                            forKey:@"layout"];
                                    [self closeMenu];
                                  }]];
    }
    [self presentViewController:sheet animated:YES completion:nil];
}

- (void)openSpeedMenu {
    UIAlertController* sheet = [self makeSheetWithTitle:Localized(@"Vitesse", @"Speed")];
    const std::pair<NSString*, double> speeds[] = {
        {Localized(@"Normale", @"Normal"), 100},
        {Localized(@"Double", @"Double"), 200},
        {Localized(@"Au maximum", @"As fast as possible"), 0},
    };
    for (const auto& [title, speed] : speeds) {
        const double value = speed;
        [sheet addAction:[UIAlertAction
                             actionWithTitle:title
                                       style:UIAlertActionStyleDefault
                                     handler:^(UIAlertAction*) {
                                       IOSFrontend::Emulation::GetInstance().SetFrameLimit(value);
                                       [self closeMenu];
                                     }]];
    }
    [self presentViewController:sheet animated:YES completion:nil];
}

#pragma mark Touch screen

- (void)controlsView:(ControlsView*)view pressedScreenAt:(CGPoint)point {
    const CGPoint position = [_screen convertPoint:point fromView:view];
    if (CGRectContainsPoint(_screen.bounds, position)) {
        IOSFrontend::Emulation::GetInstance().TouchPressed(static_cast<u32>(position.x * _scale),
                                                           static_cast<u32>(position.y * _scale));
    }
}

- (void)controlsView:(ControlsView*)view movedOnScreenTo:(CGPoint)point {
    const CGPoint position = [_screen convertPoint:point fromView:view];
    const CGFloat x = std::clamp<CGFloat>(position.x, 0, _screen.bounds.size.width);
    const CGFloat y = std::clamp<CGFloat>(position.y, 0, _screen.bounds.size.height);
    IOSFrontend::Emulation::GetInstance().TouchMoved(static_cast<u32>(x * _scale),
                                                     static_cast<u32>(y * _scale));
}

- (void)controlsViewReleasedScreen:(ControlsView*)view {
    IOSFrontend::Emulation::GetInstance().TouchReleased();
}

@end
