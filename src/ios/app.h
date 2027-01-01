// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <string>
#import <UIKit/UIKit.h>
#include "ios/emulation.h"
#include "ios/multiplayer.h"

/// Returns the text in the language of the device.
NSString* Localized(NSString* french, NSString* english);

NSString* ToNSString(const std::string& text);
std::string ToString(NSString* text);

/// Folder where the user puts games. It shows in the Files app.
NSURL* GetGamesFolder();

/// Folder of the emulated console: saves, installed titles, and logs. It shows in the Files app
/// too, so that saves can be copied.
NSURL* GetDataFolder();

/// Whether the system lets this app create code, which makes the emulated processor much faster.
bool IsJitAvailable();

/// Reads the settings that the user chose.
IOSFrontend::Options LoadOptions();

void ShowMessage(UIViewController* controller, NSString* title, NSString* message,
                 void (^on_close)(void));

/// Shows a text field for a program, and sends the answer to it.
void AskForText(UIViewController* controller, const IOSFrontend::TextRequest& request,
                NSString* previous_text, void (^on_answer)(NSString* text));

/// Sent on the main thread when the room or its players changed.
extern NSNotificationName const RoomChangedNotification;

/// Returns nothing if there is nothing to say.
NSString* GetRoomResultText(IOSFrontend::RoomResult result);

/// Invites friends, or joins them.
@interface MultiplayerViewController : UITableViewController
/// @param code Code of an invitation, or empty.
/// @param on_close Called when it no longer shows. Can be nil.
+ (void)presentFrom:(UIViewController*)controller
               code:(const std::string&)code
            onClose:(void (^)(void))on_close;
@end

@interface LibraryViewController : UITableViewController
/// Copies games into the app, and installs CIA files.
- (void)importFiles:(NSArray<NSURL*>*)urls;
@end

@interface SettingsViewController : UITableViewController
@end

@interface GameViewController : UIViewController
- (instancetype)initWithPath:(const std::string&)path title:(NSString*)title;
/// @param code Code of an invitation, or empty.
- (void)openMultiplayerWithCode:(const std::string&)code;
/// Shows a message over the game, which goes on.
- (void)showRoomMessage:(NSString*)message;
@end

@class ControlsView;

@protocol ControlsViewDelegate <NSObject>
- (void)controlsView:(ControlsView*)view pressedScreenAt:(CGPoint)point;
- (void)controlsView:(ControlsView*)view movedOnScreenTo:(CGPoint)point;
- (void)controlsViewReleasedScreen:(ControlsView*)view;
@end

/// Buttons drawn over the game. Touches outside them go to the touch screen of the console.
@interface ControlsView : UIView
@property(nonatomic, weak) id<ControlsViewDelegate> delegate;
/// Whether a game controller replaces the buttons.
@property(nonatomic, readonly) BOOL buttonsHidden;
/// Called when buttonsHidden changes.
@property(nonatomic, copy) void (^onButtonsHiddenChange)(void);

/// Height that the buttons take at the bottom of a portrait screen, without the safe area.
+ (CGFloat)portraitHeightForWidth:(CGFloat)width;
/// Free place between the buttons in portrait.
@property(nonatomic, readonly) CGPoint portraitMenuCenter;
@end
