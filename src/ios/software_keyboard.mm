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
        return [NSString
            stringWithFormat:Localized(@"Maximum %d caractères.", @"At most %d characters."),
                             config.max_text_length];
    case ValidationError::BlankInputNotAllowed:
    case ValidationError::EmptyInputNotAllowed:
        return Localized(@"Écris quelque chose.", @"Write something.");
    default:
        return Localized(@"Ce texte est refusé.", @"This text is not accepted.");
    }
}

NSArray<NSString*>* GetButtonTitles(const Frontend::KeyboardConfig& config) {
    const auto get_title = [&config](std::size_t index, NSString* usual_title) {
        const auto& titles = config.button_text;
        return index < titles.size() && !titles[index].empty() ? ToNSString(titles[index])
                                                               : usual_title;
    };
    // The texts are always in this order, even when there are fewer buttons.
    NSString* cancel = get_title(0, Localized(@"Annuler", @"Cancel"));
    NSString* forgot = get_title(1, Localized(@"J'ai oublié", @"I forgot"));
    NSString* confirm = get_title(2, @"OK");
    switch (config.button_config) {
    case Frontend::ButtonConfig::Dual:
        return @[ cancel, confirm ];
    case Frontend::ButtonConfig::Triple:
        return @[ cancel, forgot, confirm ];
    default:
        return @[ confirm ];
    }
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
