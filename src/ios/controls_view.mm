// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cmath>
#import <GameController/GameController.h>
#include "ios/app.h"

namespace {

namespace NativeButton = Settings::NativeButton;
namespace NativeAnalog = Settings::NativeAnalog;

struct ButtonShape {
    int id;
    CGRect frame;
    NSString* label;
    bool is_round;
};

/// What a finger is doing. It keeps the same role until it is lifted.
enum class TouchRole {
    Buttons,
    CirclePad,
    Screen,
    None,
};

struct ActiveTouch {
    UITouch* touch;
    TouchRole role;
};

using ButtonStates = std::array<bool, NativeButton::NumButtons>;

CGPoint GetCenter(CGRect rect) {
    return CGPointMake(CGRectGetMidX(rect), CGRectGetMidY(rect));
}

CGRect MakeSquare(CGFloat center_x, CGFloat center_y, CGFloat size) {
    return CGRectMake(center_x - size / 2, center_y - size / 2, size, size);
}

} // Anonymous namespace

@interface ControlsView ()
@property(nonatomic, readwrite) BOOL buttonsHidden;
@end

@implementation ControlsView {
    std::vector<ButtonShape> _buttons;
    std::vector<ActiveTouch> _touches;
    ButtonStates _touchStates;
    ButtonStates _controllerStates;
    CGRect _circlePad;
    CGPoint _circlePadPosition; // Between -1 and 1, down is positive.
    CGRect _directionPad;
    UIImpactFeedbackGenerator* _feedback;
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.multipleTouchEnabled = YES;
        self.opaque = NO;
        self.backgroundColor = UIColor.clearColor;
        self.contentMode = UIViewContentModeRedraw;
        _feedback = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];

        NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
        [center addObserver:self
                   selector:@selector(controllersChanged)
                       name:GCControllerDidConnectNotification
                     object:nil];
        [center addObserver:self
                   selector:@selector(controllersChanged)
                       name:GCControllerDidDisconnectNotification
                     object:nil];
        [self controllersChanged];
    }
    return self;
}

- (void)setButtonsHidden:(BOOL)buttonsHidden {
    if (_buttonsHidden == buttonsHidden) {
        return;
    }
    _buttonsHidden = buttonsHidden;
    [self setNeedsLayout];
    if (self.onButtonsHiddenChange) {
        self.onButtonsHiddenChange();
    }
}

#pragma mark Layout

- (void)layoutSubviews {
    [super layoutSubviews];
    _buttons.clear();
    _circlePad = CGRectZero;
    _directionPad = CGRectZero;
    if (!_buttonsHidden) {
        const CGRect area = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
        if (self.bounds.size.height > self.bounds.size.width) {
            [self layoutPortrait:area];
        } else {
            [self layoutLandscape:area];
        }
    }
    [self setNeedsDisplay];
}

- (void)addButton:(int)identifier label:(NSString*)label frame:(CGRect)frame round:(BOOL)round {
    _buttons.push_back({identifier, frame, label, static_cast<bool>(round)});
}

- (void)addFaceButtonsAt:(CGPoint)center unit:(CGFloat)unit {
    const CGFloat size = unit * 0.95;
    const CGFloat offset = unit * 0.92;
    [self addButton:NativeButton::A
              label:@"A"
              frame:MakeSquare(center.x + offset, center.y, size)
              round:YES];
    [self addButton:NativeButton::B
              label:@"B"
              frame:MakeSquare(center.x, center.y + offset, size)
              round:YES];
    [self addButton:NativeButton::X
              label:@"X"
              frame:MakeSquare(center.x, center.y - offset, size)
              round:YES];
    [self addButton:NativeButton::Y
              label:@"Y"
              frame:MakeSquare(center.x - offset, center.y, size)
              round:YES];
}

+ (CGFloat)portraitUnitForWidth:(CGFloat)width {
    return std::min<CGFloat>(width / 7.2, 64);
}

+ (CGFloat)portraitHeightForWidth:(CGFloat)width {
    // Matches the positions in layoutPortrait.
    return [self portraitUnitForWidth:width] * (0.62 + 1.55 + 2.2) + 12;
}

- (CGPoint)portraitMenuCenter {
    const CGRect area = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat unit = [ControlsView portraitUnitForWidth:area.size.width];
    const CGFloat top =
        CGRectGetMaxY(area) - [ControlsView portraitHeightForWidth:area.size.width] + 6;
    return CGPointMake(CGRectGetMidX(area), top + unit * 0.31);
}

/// Both screens are at the top, so the buttons go below them.
- (void)layoutPortrait:(CGRect)area {
    const CGFloat unit = [ControlsView portraitUnitForWidth:area.size.width];
    const CGFloat left = CGRectGetMinX(area) + unit * 0.3;
    const CGFloat right = CGRectGetMaxX(area) - unit * 0.3;
    const CGFloat bottom = CGRectGetMaxY(area) - 6;

    const CGFloat small_height = unit * 0.62;
    const CGFloat small_width = unit * 1.15;
    const CGFloat small_y = bottom - small_height;
    const CGFloat middle = CGRectGetMidX(area);
    [self addButton:NativeButton::Select
              label:@"SELECT"
              frame:CGRectMake(middle - small_width * 1.6, small_y, small_width, small_height)
              round:NO];
    [self addButton:NativeButton::Home
              label:@"HOME"
              frame:CGRectMake(middle - small_width * 0.5, small_y, small_width, small_height)
              round:NO];
    [self addButton:NativeButton::Start
              label:@"START"
              frame:CGRectMake(middle + small_width * 0.6, small_y, small_width, small_height)
              round:NO];

    const CGFloat face_y = small_y - unit * 1.55;
    [self addFaceButtonsAt:CGPointMake(right - unit * 1.4, face_y) unit:unit];
    _circlePad = MakeSquare(left + unit * 0.95, face_y - unit * 0.55, unit * 1.9);
    _directionPad = MakeSquare(left + unit * 2.55, face_y + unit * 0.55, unit * 1.7);

    const CGFloat shoulder_y = face_y - unit * 2.2;
    const CGFloat shoulder_width = unit * 1.25;
    const CGFloat gap = unit * 0.12;
    [self addButton:NativeButton::L
              label:@"L"
              frame:CGRectMake(left, shoulder_y, shoulder_width, small_height)
              round:NO];
    [self
        addButton:NativeButton::ZL
            label:@"ZL"
            frame:CGRectMake(left + shoulder_width + gap, shoulder_y, shoulder_width, small_height)
            round:NO];
    [self addButton:NativeButton::ZR
              label:@"ZR"
              frame:CGRectMake(right - shoulder_width * 2 - gap, shoulder_y, shoulder_width,
                               small_height)
              round:NO];
    [self addButton:NativeButton::R
              label:@"R"
              frame:CGRectMake(right - shoulder_width, shoulder_y, shoulder_width, small_height)
              round:NO];
}

/// The game fills the screen, so the buttons go over its edges.
- (void)layoutLandscape:(CGRect)area {
    const CGFloat unit = std::min<CGFloat>(area.size.height / 6.6, 62);
    const CGFloat left = CGRectGetMinX(area) + unit * 0.2;
    const CGFloat right = CGRectGetMaxX(area) - unit * 0.2;
    const CGFloat top = CGRectGetMinY(area) + unit * 0.15;
    const CGFloat bottom = CGRectGetMaxY(area) - unit * 0.15;
    const CGFloat small_height = unit * 0.62;
    const CGFloat small_width = unit * 1.15;
    const CGFloat gap = unit * 0.12;

    [self addButton:NativeButton::L
              label:@"L"
              frame:CGRectMake(left, top, small_width, small_height)
              round:NO];
    [self addButton:NativeButton::ZL
              label:@"ZL"
              frame:CGRectMake(left + small_width + gap, top, small_width, small_height)
              round:NO];
    [self addButton:NativeButton::ZR
              label:@"ZR"
              frame:CGRectMake(right - small_width * 2 - gap, top, small_width, small_height)
              round:NO];
    [self addButton:NativeButton::R
              label:@"R"
              frame:CGRectMake(right - small_width, top, small_width, small_height)
              round:NO];

    _circlePad = MakeSquare(left + unit * 1.0, top + small_height + unit * 1.35, unit * 1.95);
    _directionPad = MakeSquare(left + unit * 1.0, bottom - unit * 0.95, unit * 1.75);
    [self addFaceButtonsAt:CGPointMake(right - unit * 1.4, top + small_height + unit * 1.75)
                      unit:unit];

    // In the middle, because the touch screen is in the corner.
    const CGFloat small_y = bottom - small_height;
    const CGFloat middle = CGRectGetMidX(area);
    [self addButton:NativeButton::Select
              label:@"SELECT"
              frame:CGRectMake(middle - small_width * 1.5 - gap, small_y, small_width, small_height)
              round:NO];
    [self addButton:NativeButton::Home
              label:@"HOME"
              frame:CGRectMake(middle - small_width * 0.5, small_y, small_width, small_height)
              round:NO];
    [self addButton:NativeButton::Start
              label:@"START"
              frame:CGRectMake(middle + small_width * 0.5 + gap, small_y, small_width, small_height)
              round:NO];
}

#pragma mark Drawing

- (void)drawRect:(CGRect)rect {
    for (const auto& button : _buttons) {
        const CGFloat radius =
            button.is_round ? button.frame.size.width / 2 : button.frame.size.height * 0.35;
        UIBezierPath* path = [UIBezierPath bezierPathWithRoundedRect:button.frame
                                                        cornerRadius:radius];
        [self drawPath:path pressed:_touchStates[button.id]];
        [self drawLabel:button.label
                inFrame:button.frame
                   size:button.is_round
                            ? button.frame.size.height * 0.45
                            : button.frame.size.height * (button.label.length > 2 ? 0.36 : 0.52)];
    }

    if (!CGRectIsEmpty(_circlePad)) {
        [self drawPath:[UIBezierPath bezierPathWithOvalInRect:_circlePad] pressed:NO];
        const CGFloat radius = _circlePad.size.width / 2;
        const CGPoint center = GetCenter(_circlePad);
        const CGFloat knob = _circlePad.size.width * 0.5;
        const CGRect knob_frame = MakeSquare(center.x + _circlePadPosition.x * radius * 0.6,
                                             center.y + _circlePadPosition.y * radius * 0.6, knob);
        [self drawPath:[UIBezierPath bezierPathWithOvalInRect:knob_frame]
               pressed:_circlePadPosition.x != 0 || _circlePadPosition.y != 0];
    }

    if (!CGRectIsEmpty(_directionPad)) {
        const CGFloat arm = _directionPad.size.width / 3;
        const CGPoint center = GetCenter(_directionPad);
        const struct {
            int id;
            CGFloat x;
            CGFloat y;
            NSString* label;
        } arms[] = {
            {NativeButton::Up, 0, -1, @"▲"},
            {NativeButton::Down, 0, 1, @"▼"},
            {NativeButton::Left, -1, 0, @"◀"},
            {NativeButton::Right, 1, 0, @"▶"},
        };
        for (const auto& direction : arms) {
            const CGRect frame =
                MakeSquare(center.x + direction.x * arm, center.y + direction.y * arm, arm * 0.98);
            [self drawPath:[UIBezierPath bezierPathWithRoundedRect:frame cornerRadius:arm * 0.2]
                   pressed:_touchStates[direction.id]];
            // U+FE0E asks for a plain symbol instead of an emoji.
            [self drawLabel:[direction.label stringByAppendingString:@"\uFE0E"]
                    inFrame:frame
                       size:arm * 0.4];
        }
    }
}

- (void)drawPath:(UIBezierPath*)path pressed:(BOOL)pressed {
    [[UIColor colorWithWhite:pressed ? 0.9 : 0.25 alpha:0.45] setFill];
    [path fill];
    [[UIColor colorWithWhite:1 alpha:0.5] setStroke];
    path.lineWidth = 1;
    [path stroke];
}

- (void)drawLabel:(NSString*)label inFrame:(CGRect)frame size:(CGFloat)size {
    NSDictionary* attributes = @{
        NSFontAttributeName : [UIFont systemFontOfSize:size weight:UIFontWeightSemibold],
        NSForegroundColorAttributeName : [UIColor colorWithWhite:1 alpha:0.9],
    };
    const CGSize text_size = [label sizeWithAttributes:attributes];
    [label drawAtPoint:CGPointMake(CGRectGetMidX(frame) - text_size.width / 2,
                                   CGRectGetMidY(frame) - text_size.height / 2)
        withAttributes:attributes];
}

#pragma mark Touches

- (int)buttonAt:(CGPoint)point {
    for (const auto& button : _buttons) {
        // Fingers are not precise, so accept touches slightly outside.
        if (CGRectContainsPoint(CGRectInset(button.frame, -5, -5), point)) {
            return button.id;
        }
    }
    return -1;
}

- (TouchRole)roleAt:(CGPoint)point {
    if (CGRectContainsPoint(CGRectInset(_circlePad, -8, -8), point) && !CGRectIsEmpty(_circlePad)) {
        return TouchRole::CirclePad;
    }
    if ([self buttonAt:point] >= 0 ||
        (!CGRectIsEmpty(_directionPad) && CGRectContainsPoint(_directionPad, point))) {
        return TouchRole::Buttons;
    }
    for (const auto& active : _touches) {
        // The console only has one touch point.
        if (active.role == TouchRole::Screen) {
            return TouchRole::None;
        }
    }
    return TouchRole::Screen;
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    for (UITouch* touch in touches) {
        const CGPoint point = [touch locationInView:self];
        const TouchRole role = [self roleAt:point];
        _touches.push_back({touch, role});
        if (role == TouchRole::Screen) {
            [self.delegate controlsView:self pressedScreenAt:point];
        }
    }
    [self updateStates];
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    for (const auto& active : _touches) {
        if (active.role == TouchRole::Screen && [touches containsObject:active.touch]) {
            [self.delegate controlsView:self movedOnScreenTo:[active.touch locationInView:self]];
        }
    }
    [self updateStates];
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [self removeTouches:touches];
}

- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [self removeTouches:touches];
}

- (void)removeTouches:(NSSet<UITouch*>*)touches {
    for (auto it = _touches.begin(); it != _touches.end();) {
        if (![touches containsObject:it->touch]) {
            ++it;
            continue;
        }
        const bool was_on_screen = it->role == TouchRole::Screen;
        it = _touches.erase(it);
        if (was_on_screen) {
            [self.delegate controlsViewReleasedScreen:self];
        }
    }
    [self updateStates];
}

/// Works out all buttons again from the fingers, so that sliding between buttons works.
- (void)updateStates {
    ButtonStates states{};
    CGPoint circle_pad = CGPointZero;
    for (const auto& active : _touches) {
        const CGPoint point = [active.touch locationInView:self];
        if (active.role == TouchRole::CirclePad) {
            const CGPoint center = GetCenter(_circlePad);
            const CGFloat radius = _circlePad.size.width / 2;
            CGFloat x = (point.x - center.x) / radius;
            CGFloat y = (point.y - center.y) / radius;
            const CGFloat length = std::hypot(x, y);
            if (length > 1) {
                x /= length;
                y /= length;
            }
            circle_pad = CGPointMake(x, y);
        } else if (active.role == TouchRole::Buttons) {
            const int button = [self buttonAt:point];
            if (button >= 0) {
                states[button] = true;
            } else if (CGRectContainsPoint(CGRectInset(_directionPad, -20, -20), point)) {
                [self addDirectionsAt:point to:states];
            }
        }
    }

    bool newly_pressed = false;
    for (std::size_t i = 0; i < states.size(); ++i) {
        newly_pressed |= states[i] && !_touchStates[i];
    }
    if (newly_pressed) {
        [_feedback impactOccurred];
    }
    if (states != _touchStates || !CGPointEqualToPoint(circle_pad, _circlePadPosition)) {
        [self setNeedsDisplay];
    }
    _touchStates = states;
    _circlePadPosition = circle_pad;

    [self sendButtons];
    auto& input = IOSFrontend::Emulation::GetInstance().GetInput();
    input.SetStick(NativeAnalog::CirclePad, static_cast<float>(circle_pad.x),
                   static_cast<float>(-circle_pad.y));
}

- (void)addDirectionsAt:(CGPoint)point to:(ButtonStates&)states {
    const CGPoint center = GetCenter(_directionPad);
    const CGFloat x = point.x - center.x;
    const CGFloat y = point.y - center.y;
    // Eight directions of 45 degrees each: a direction is on when it is at most 67.5 degrees away.
    const CGFloat threshold = std::hypot(x, y) * std::cos(67.5 * M_PI / 180);
    if (std::hypot(x, y) < _directionPad.size.width * 0.08) {
        return;
    }
    states[NativeButton::Right] |= x > threshold;
    states[NativeButton::Left] |= -x > threshold;
    states[NativeButton::Down] |= y > threshold;
    states[NativeButton::Up] |= -y > threshold;
}

- (void)sendButtons {
    auto& input = IOSFrontend::Emulation::GetInstance().GetInput();
    for (int i = 0; i < NativeButton::NumButtons; ++i) {
        input.SetButton(i, _touchStates[i] || _controllerStates[i]);
    }
}

#pragma mark Game controllers

- (void)controllersChanged {
    GCController* connected = nil;
    for (GCController* controller in GCController.controllers) {
        if (controller.extendedGamepad) {
            connected = controller;
        }
        controller.extendedGamepad.valueChangedHandler = nil;
    }
    _controllerStates = {};
    [self sendButtons];
    if (!connected) {
        self.buttonsHidden = NO;
    }

    __weak ControlsView* weak_self = self;
    connected.extendedGamepad.valueChangedHandler =
        ^(GCExtendedGamepad* gamepad, GCControllerElement* element) {
          [weak_self gamepadChanged:gamepad];
        };
}

- (void)gamepadChanged:(GCExtendedGamepad*)gamepad {
    // Buttons go by their place: the right one is A on the console.
    ButtonStates states{};
    states[NativeButton::A] = gamepad.buttonB.pressed;
    states[NativeButton::B] = gamepad.buttonA.pressed;
    states[NativeButton::X] = gamepad.buttonY.pressed;
    states[NativeButton::Y] = gamepad.buttonX.pressed;
    states[NativeButton::Up] = gamepad.dpad.up.pressed;
    states[NativeButton::Down] = gamepad.dpad.down.pressed;
    states[NativeButton::Left] = gamepad.dpad.left.pressed;
    states[NativeButton::Right] = gamepad.dpad.right.pressed;
    states[NativeButton::L] = gamepad.leftShoulder.pressed;
    states[NativeButton::R] = gamepad.rightShoulder.pressed;
    states[NativeButton::ZL] = gamepad.leftTrigger.pressed;
    states[NativeButton::ZR] = gamepad.rightTrigger.pressed;
    states[NativeButton::Start] = gamepad.buttonMenu.pressed;
    states[NativeButton::Select] = gamepad.buttonOptions.pressed;
    states[NativeButton::Home] = gamepad.buttonHome.pressed;
    _controllerStates = states;
    [self sendButtons];
    // Some connected controllers are never used, so wait for the first button.
    if (std::find(states.begin(), states.end(), true) != states.end()) {
        self.buttonsHidden = YES;
    }

    auto& input = IOSFrontend::Emulation::GetInstance().GetInput();
    input.SetStick(NativeAnalog::CirclePad, gamepad.leftThumbstick.xAxis.value,
                   gamepad.leftThumbstick.yAxis.value);
    input.SetStick(NativeAnalog::CStick, gamepad.rightThumbstick.xAxis.value,
                   gamepad.rightThumbstick.yAxis.value);
}

@end
