// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#import <AVFoundation/AVFoundation.h>
#include "ios/app.h"
#include "network/online/online.h"

using IOSFrontend::Multiplayer;

static NSNotificationName const RoomLostNotification = @"RoomLost";

@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow* window;
@end

@implementation SceneDelegate {
    LibraryViewController* _library;
    UIBackgroundTaskIdentifier _backgroundTask;
}

- (void)scene:(UIScene*)scene
    willConnectToSession:(UISceneSession*)session
                 options:(UISceneConnectionOptions*)options {
    if (![scene isKindOfClass:UIWindowScene.class]) {
        return;
    }
    _library = [[LibraryViewController alloc] initWithStyle:UITableViewStylePlain];
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
    self.window.tintColor = [UIColor colorWithRed:0.86 green:0.16 blue:0.19 alpha:1.0];
    self.window.rootViewController =
        [[UINavigationController alloc] initWithRootViewController:_library];
    [self.window makeKeyAndVisible];

    _backgroundTask = UIBackgroundTaskInvalid;
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(roomLost:)
                                               name:RoomLostNotification
                                             object:nil];
    if (options.URLContexts.count > 0) {
        [self scene:scene openURLContexts:options.URLContexts];
    }
}

- (void)scene:(UIScene*)scene openURLContexts:(NSSet<UIOpenURLContext*>*)contexts {
    NSMutableArray<NSURL*>* urls = [NSMutableArray array];
    for (UIOpenURLContext* context in contexts) {
        if (context.URL.isFileURL) {
            [urls addObject:context.URL];
            continue;
        }
        const std::string code = Network::ParseRoomCode(ToString(context.URL.absoluteString));
        if (!code.empty()) {
            [self openInvitation:code];
        }
    }
    if (urls.count > 0) {
        [_library importFiles:urls];
    }
}

#pragma mark Multiplayer

/// The game that is running, or nil.
- (GameViewController*)game {
    UIViewController* controller = self.window.rootViewController.presentedViewController;
    return [controller isKindOfClass:GameViewController.class]
               ? static_cast<GameViewController*>(controller)
               : nil;
}

- (void)openInvitation:(const std::string&)code {
    if (GameViewController* game = [self game]) {
        [game openMultiplayerWithCode:code];
        return;
    }
    UIViewController* root = self.window.rootViewController;
    const std::string room_code = code;
    void (^open)(void) = ^{
      [MultiplayerViewController presentFrom:root code:room_code onClose:nil];
    };
    // When the invitation starts the app, the library is not there yet.
    dispatch_async(dispatch_get_main_queue(), ^{
      if (root.presentedViewController) {
          [root dismissViewControllerAnimated:NO completion:open];
      } else {
          open();
      }
    });
}

- (void)roomLost:(NSNotification*)notification {
    NSString* message = notification.object;
    if (GameViewController* game = [self game]) {
        [game showRoomMessage:message];
        return;
    }
    UIViewController* controller = self.window.rootViewController;
    while (controller.presentedViewController &&
           ![controller.presentedViewController isKindOfClass:UIAlertController.class]) {
        controller = controller.presentedViewController;
    }
    if (!controller.presentedViewController) {
        ShowMessage(controller, Localized(@"Multijoueur", @"Multiplayer"), message, nil);
    }
}

- (void)sceneDidEnterBackground:(UIScene*)scene {
    if (!Multiplayer::GetInstance().IsInRoom()) {
        return;
    }
    // Asks for a little more time, so that the player can send the code with another app.
    _backgroundTask = [UIApplication.sharedApplication beginBackgroundTaskWithExpirationHandler:^{
      [self endBackgroundTask];
    }];
}

- (void)sceneWillEnterForeground:(UIScene*)scene {
    [self endBackgroundTask];
}

- (void)endBackgroundTask {
    if (_backgroundTask != UIBackgroundTaskInvalid) {
        [UIApplication.sharedApplication endBackgroundTask:_backgroundTask];
        _backgroundTask = UIBackgroundTaskInvalid;
    }
}

@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation AppDelegate

- (BOOL)application:(UIApplication*)application
    didFinishLaunchingWithOptions:(NSDictionary*)options {
    // Play sound even when the phone is on silent, like other games with their own volume.
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryPlayback error:nil];
    [AVAudioSession.sharedInstance setActive:YES error:nil];

    IOSFrontend::Emulation::GetInstance().Initialize(ToString(GetDataFolder().path));
    // For automatic checks, with "-onlineService <address>".
    if (NSString* service = [NSUserDefaults.standardUserDefaults stringForKey:@"onlineService"]) {
        Settings::values.web_api_url = ToString(service);
    }
    Multiplayer::GetInstance().Initialize(
        [] {
            dispatch_async(dispatch_get_main_queue(), ^{
              [NSNotificationCenter.defaultCenter postNotificationName:RoomChangedNotification
                                                                object:nil];
            });
        },
        [](IOSFrontend::RoomResult result) {
            NSString* text = GetRoomResultText(result);
            dispatch_async(dispatch_get_main_queue(), ^{
              [NSNotificationCenter.defaultCenter postNotificationName:RoomLostNotification
                                                                object:text];
            });
        });
    return YES;
}

- (UISceneConfiguration*)application:(UIApplication*)application
    configurationForConnectingSceneSession:(UISceneSession*)session
                                   options:(UISceneConnectionOptions*)options {
    UISceneConfiguration* configuration = [UISceneConfiguration configurationWithName:nil
                                                                          sessionRole:session.role];
    configuration.delegateClass = SceneDelegate.class;
    return configuration;
}

@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass(AppDelegate.class));
    }
}
