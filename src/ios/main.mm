// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#import <AVFoundation/AVFoundation.h>
#include "ios/app.h"

@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow* window;
@end

@implementation SceneDelegate {
    LibraryViewController* _library;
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

    if (options.URLContexts.count > 0) {
        [self scene:scene openURLContexts:options.URLContexts];
    }
}

- (void)scene:(UIScene*)scene openURLContexts:(NSSet<UIOpenURLContext*>*)contexts {
    NSMutableArray<NSURL*>* urls = [NSMutableArray array];
    for (UIOpenURLContext* context in contexts) {
        if (context.URL.isFileURL) {
            [urls addObject:context.URL];
        }
    }
    if (urls.count > 0) {
        [_library importFiles:urls];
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
