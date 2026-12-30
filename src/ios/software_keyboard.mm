// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "ios/app.h"

namespace {

NSString* GetRefusalText(const IOSFrontend::TextRequest& request) {
    using Frontend::ValidationError;
    const auto& config = request.config;
    switch (request.refusal) {
    case ValidationError::None:
        return request.message.empty() ? nil : ToNSString(request.message);
    case ValidationError::MaxDigitsExceeded:
        return [NSString stringWithFormat:Localized(@"Maximum %d chiffres.", @"At most %d digits."),
                                          config.max_digits];
    case ValidationError::AtSignNotAllowed:
        return Localized(@"Le signe @ est interdit.", @"The @ sign is not allowed.");
    case ValidationError::PercentNotAllowed:
        return Localized(@"Le signe % est interdit.", @"The % sign is not allowed.");
    case ValidationError::BackslashNotAllowed:
        return Localized(@"Le signe \\ est interdit.", @"The \\ sign is not allowed.");
    case ValidationError::FixedLengthRequired:
        return [NSString stringWithFormat:Localized(@"Il faut exactement %d caractères.",
                                                    @"Exactly %d characters are needed."),
                                          config.max_text_length];
    case ValidationError::MaxLengthExceeded:
        return [NSString stringWithFormat:Localized(@"Maximum %d caractères.",
                                                    @"At most %d characters."),
                                          config.max_text_length];
    case ValidationError::BlankInputNotAllowed:
    case ValidationError::EmptyInputNotAllowed:
        return Localized(@"Écris quelque chose.", @"Write something.");
    default:
        return Localized(@"Ce texte est refusé.", @"This text is not accepted.");
    }
}

NSArray<NSString*>* GetButtonTitles(const Frontend::KeyboardConfig& config) {
    NSArray<NSString*>* titles = nil;
    switch (config.button_config) {
    case Frontend::ButtonConfig::Dual:
        titles = @[ Localized(@"Annuler", @"Cancel"), @"OK" ];
        break;
    case Frontend::ButtonConfig::Triple:
        titles =
            @[ Localized(@"Annuler", @"Cancel"), Localized(@"J'ai oublié", @"I forgot"), @"OK" ];
        break;
    default:
        titles = @[ @"OK" ];
        break;
    }
    NSMutableArray<NSString*>* result = [titles mutableCopy];
    for (NSUInteger i = 0; i < result.count && i < config.button_text.size(); ++i) {
        if (!config.button_text[i].empty()) {
            result[i] = ToNSString(config.button_text[i]);
        }
    }
    return result;
}

} // Anonymous namespace

void AskForText(UIViewController* controller, const IOSFrontend::TextRequest& request,
                NSString* previous_text, void (^on_answer)(NSString* text)) {
    const auto& config = request.config;
    NSString* hint = ToNSString(config.hint_text);
    UIAlertController* alert =
        [UIAlertController alertControllerWithTitle:hint.length > 0 ? hint : @"Z Emu"
                                            message:GetRefusalText(request)
                                     preferredStyle:UIAlertControllerStyleAlert];
    const BOOL is_number = config.type == Frontend::KeyboardType::NumPad;
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
        field.text = previous_text;
        field.placeholder = hint;
        field.keyboardType = is_number ? UIKeyboardTypeNumberPad : UIKeyboardTypeDefault;
        field.autocorrectionType = UITextAutocorrectionTypeNo;
    }];

    NSArray<NSString*>* titles = GetButtonTitles(config);
    __weak UIAlertController* weak_alert = alert;
    for (NSUInteger i = 0; i < titles.count; ++i) {
        const BOOL is_confirmation = i + 1 == titles.count;
        UIAlertAction* action = [UIAlertAction
            actionWithTitle:titles[i]
                      style:UIAlertActionStyleDefault
                    handler:^(UIAlertAction*) {
                        NSString* text = weak_alert.textFields.firstObject.text ?: @"";
                        on_answer(text);
                        IOSFrontend::Emulation::GetInstance().AnswerText(ToString(text),
                                                                         static_cast<u8>(i));
                    }];
        [alert addAction:action];
        if (is_confirmation) {
            alert.preferredAction = action;
        }
    }
    [controller presentViewController:alert animated:YES completion:nil];
}
