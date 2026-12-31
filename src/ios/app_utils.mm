// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#import <Foundation/Foundation.h>
#include <sys/types.h>
#include <unistd.h>
#include "core/hle/service/cfg/cfg.h"
#include "ios/app.h"

extern "C" int csops(pid_t pid, unsigned int ops, void* useraddr, size_t usersize);

NSString* Localized(NSString* french, NSString* english) {
    static const BOOL is_french = [NSLocale.preferredLanguages.firstObject hasPrefix:@"fr"];
    return is_french ? french : english;
}

NSString* ToNSString(const std::string& text) {
    // Titles come from files, so they may not be valid.
    return [NSString stringWithUTF8String:text.c_str()] ?: @"?";
}

std::string ToString(NSString* text) {
    return text.UTF8String ?: "";
}

/// Finds a folder by either of its names, so that it stays the same if the language changes.
static NSURL* GetDocumentsFolder(NSString* french, NSString* english) {
    NSFileManager* files = NSFileManager.defaultManager;
    NSURL* documents =
        [files URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    for (NSString* name in @[ french, english ]) {
        NSURL* folder = [documents URLByAppendingPathComponent:name isDirectory:YES];
        if ([files fileExistsAtPath:folder.path]) {
            return folder;
        }
    }
    NSURL* folder = [documents URLByAppendingPathComponent:Localized(french, english)
                                               isDirectory:YES];
    [files createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil];
    return folder;
}

NSURL* GetGamesFolder() {
    NSURL* folder = GetDocumentsFolder(@"Jeux", @"Games");
    // Games are large, and would fill the online storage of the user.
    [folder setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];
    return folder;
}

NSURL* GetDataFolder() {
    return GetDocumentsFolder(@"Données", @"Data");
}

bool IsJitAvailable() {
#if TARGET_OS_SIMULATOR
    return false;
#else
    // iOS only allows it while a debugger is attached. Since iOS 26, that is no longer enough:
    // the debugger also has to prepare the memory, which Z Emu does not support.
    if (@available(iOS 26, *)) {
        return false;
    }
    constexpr unsigned int CS_OPS_STATUS = 0;
    constexpr uint32_t CS_DEBUGGED = 0x10000000;
    uint32_t flags = 0;
    return csops(getpid(), CS_OPS_STATUS, &flags, sizeof(flags)) == 0 && (flags & CS_DEBUGGED) != 0;
#endif
}

static int GetSystemLanguage() {
    static NSDictionary<NSString*, NSNumber*>* const languages = @{
        @"ja" : @(Service::CFG::LANGUAGE_JP),
        @"fr" : @(Service::CFG::LANGUAGE_FR),
        @"de" : @(Service::CFG::LANGUAGE_DE),
        @"it" : @(Service::CFG::LANGUAGE_IT),
        @"es" : @(Service::CFG::LANGUAGE_ES),
        @"ko" : @(Service::CFG::LANGUAGE_KO),
        @"nl" : @(Service::CFG::LANGUAGE_NL),
        @"pt" : @(Service::CFG::LANGUAGE_PT),
        @"ru" : @(Service::CFG::LANGUAGE_RU),
    };
    NSString* code = [NSLocale.preferredLanguages.firstObject substringToIndex:2];
    NSNumber* language = languages[code];
    return language ? language.intValue : Service::CFG::LANGUAGE_EN;
}

IOSFrontend::Options LoadOptions() {
    NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
    [defaults registerDefaults:@{
        @"resolution" : @2,
        @"new3ds" : @YES,
        @"cpuClock" : @100,
        @"layout" : @(static_cast<int>(Settings::LayoutOption::LargeScreen)),
        @"linearFiltering" : @YES,
        @"screenUpscaler" : @(static_cast<int>(Settings::ScreenUpscaler::None)),
        @"asyncShaders" : @YES,
        @"hwShaders" : @YES,
        @"sound" : @YES,
        @"volume" : @100,
    }];
    IOSFrontend::Options options;
    options.resolution_factor =
        static_cast<u32>(std::clamp<NSInteger>([defaults integerForKey:@"resolution"], 1, 6));
    options.is_new_3ds = [defaults boolForKey:@"new3ds"];
    options.cpu_clock_percentage =
        static_cast<s32>(std::clamp<NSInteger>([defaults integerForKey:@"cpuClock"], 25, 200));
    options.landscape_layout =
        static_cast<Settings::LayoutOption>([defaults integerForKey:@"layout"]);
    options.linear_filtering = [defaults boolForKey:@"linearFiltering"];
    options.screen_upscaler =
        static_cast<Settings::ScreenUpscaler>([defaults integerForKey:@"screenUpscaler"]);
    options.async_shader_compilation = [defaults boolForKey:@"asyncShaders"];
    // These two are not in the settings: they are for launch arguments.
    options.use_hw_shaders = [defaults boolForKey:@"hwShaders"];
    options.flush_log = [defaults boolForKey:@"flushLog"];
    options.enable_sound = [defaults boolForKey:@"sound"];
    options.volume =
        static_cast<float>(std::clamp<NSInteger>([defaults integerForKey:@"volume"], 0, 100)) /
        100.0f;
    options.use_jit = IsJitAvailable();
    options.language = GetSystemLanguage();
    return options;
}

void ShowMessage(UIViewController* controller, NSString* title, NSString* message,
                 void (^on_close)(void)) {
    UIAlertController* alert =
        [UIAlertController alertControllerWithTitle:title
                                            message:message
                                     preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK"
                                              style:UIAlertActionStyleDefault
                                            handler:^(UIAlertAction*) {
                                              if (on_close) {
                                                  on_close();
                                              }
                                            }]];
    [controller presentViewController:alert animated:YES completion:nil];
}
